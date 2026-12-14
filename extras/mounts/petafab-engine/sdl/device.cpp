// SDL renderer and optional GLES bindings. One window per Node environment. All pixel
// transfers are synchronous, so the addon never owns a JS buffer after return.
#include <node_api.h>
#include <SDL3/SDL.h>
#ifdef PETAFAB_GLES
#include <GLES3/gl3.h>
#endif
#include <nlohmann/json.hpp>
#include <algorithm>
#include <stdexcept>
#include <optional>
#include <vector>
#include <string>
#include <unordered_map>
using Json = nlohmann::json;
using std::string;

static void check(bool ok) {
    if (!ok) throw std::runtime_error(SDL_GetError());
}
#ifdef PETAFAB_GLES
static GLuint link(const string& vertex, const string& fragment) {
    GLuint program=glCreateProgram();
    for (auto type : {GL_VERTEX_SHADER,GL_FRAGMENT_SHADER}) {
        GLuint shader=glCreateShader(type);
        const char* src=type==GL_VERTEX_SHADER ? vertex.c_str() : fragment.c_str();
        glShaderSource(shader,1,&src,nullptr);
        glCompileShader(shader);
        GLint ok;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if (!ok) {
            char log[2048]={};
            glGetShaderInfoLog(shader,sizeof log,nullptr,log);
            throw std::runtime_error(log);
        }
        glAttachShader(program,shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint ok;
    glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if (!ok) {
        char log[2048]={};
        glGetProgramInfoLog(program,sizeof log,nullptr,log);
        throw std::runtime_error(log);
    }
    return program;
}
#endif

struct Device {
    SDL_Window* window=nullptr;
    SDL_Renderer* renderer=nullptr;
    SDL_Texture* surface=nullptr;
#ifdef PETAFAB_GLES
    SDL_GLContext context=nullptr;
    GLuint background=0,composite=0,overlay=0;
    std::vector<GLuint> textures;
    std::unordered_map<string,GLint> locations;
#endif
    std::optional<SDL_FingerID> primary;
    std::unordered_map<SDL_PenID,float> pressure;
    SDL_Cursor* cursor=nullptr;
    int w=0,h=0,pw=0,ph=0;
    bool initialized=false;
    Uint32 wakeId=0;

    Json size() {
        SDL_GetWindowSize(window,&w,&h);
        SDL_GetWindowSizeInPixels(window,&pw,&ph);
        SDL_Rect safe{0,0,w,h};
        if(!SDL_GetWindowSafeArea(window,&safe)) safe={0,0,w,h};
        return {{"op","resize"},{"w",w},{"h",h},{"pw",pw},{"ph",ph},
                {"safeLeft",safe.x},{"safeTop",safe.y},
                {"safeRight",std::max(0,w-safe.x-safe.w)},
                {"safeBottom",std::max(0,h-safe.y-safe.h)},
                {"full",bool(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN)}};
    }
    Json open(const Json& params) {
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"0");
        SDL_SetHint(SDL_HINT_PEN_MOUSE_EVENTS,"0");
        SDL_SetHint(SDL_HINT_PEN_TOUCH_EVENTS,"0");
        check(SDL_Init(SDL_INIT_VIDEO));
        initialized=true;
        SDL_WindowFlags flags=SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if(params.at("hidden")) flags|=SDL_WINDOW_HIDDEN;
        const string title=params.at("title");
        if(params.at("fragment")=="") {
            window=SDL_CreateWindow(title.c_str(),params.at("w"),params.at("h"),flags);
            check(window);
            // SDL tries each compiled driver until a renderer actually opens.
            const char* drivers=SDL_GetHint(SDL_HINT_RENDER_DRIVER);
            renderer=SDL_CreateRenderer(window,drivers && *drivers ? drivers :
                "metal,vulkan,direct3d12,direct3d11,direct3d,opengl,opengles2,software");
            check(renderer);
            if(!params.at("hidden")) SDL_SetRenderVSync(renderer,1);
            auto info=size();
            info["backend"]=info["renderer"]=SDL_GetRendererName(renderer);
            return info;
        }
#ifdef PETAFAB_GLES
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
        window=SDL_CreateWindow(title.c_str(),params.at("w"),params.at("h"),flags|SDL_WINDOW_OPENGL);
        check(window);
        context=SDL_GL_CreateContext(window);
        check(context);
        SDL_GL_SetSwapInterval(params.at("hidden")?0:1);
        const string vertex=params.at("vertex");
        const string source=params.at("fragment");
        background=link(vertex,"#version 300 es\n"+source);
        composite=link(vertex,R"(#version 300 es
precision highp float;
uniform sampler2D image;
in vec2 uv;
out vec4 frag;
void main(){frag=texture(image,uv);})");
        glGenTextures(1,&overlay);
        textures.resize(params.at("count").get<size_t>());
        glGenTextures(textures.size(),textures.data());
        auto info=size();
        info["backend"]="gles3";
        info["renderer"]=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        return info;
#else
        throw std::runtime_error("GLSL shader unavailable in this build");
#endif
    }
    void close() {
        if(!initialized) return;
        if(cursor) {SDL_SetCursor(SDL_GetDefaultCursor()); SDL_DestroyCursor(cursor);}
        if(renderer) SDL_DestroyRenderer(renderer);
        renderer=nullptr;
        surface=nullptr;
#ifdef PETAFAB_GLES
        // Destroying the sole context releases its GL objects, including any
        // partial initialization after a shader compilation error.
        if(context) SDL_GL_DestroyContext(context);
        context=nullptr;
        locations.clear();
        textures.clear();
#endif
        if(window) SDL_DestroyWindow(window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        initialized=false;
        window=nullptr;
        cursor=nullptr;
        primary.reset();
        pressure.clear();
    }
    ~Device() { close(); }

    void presentSurface(void* data,size_t length) {
        if(data) {
            if(length!=size_t(pw)*ph*4) throw std::runtime_error("Invalid surface upload");
            if(!surface || surface->w!=pw || surface->h!=ph) {
                if(surface) SDL_DestroyTexture(surface);
                surface=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,pw,ph);
                check(surface);
                // Skia already premultiplies the pixels. Copy the entire surface over black.
                check(SDL_SetTextureBlendMode(surface,SDL_BLENDMODE_NONE));
            }
            check(SDL_UpdateTexture(surface,nullptr,data,pw*4));
        }
        check(SDL_RenderTexture(renderer,surface,nullptr,nullptr));
    }
    void readSurface(void* data) {
        SDL_Surface* image=SDL_RenderReadPixels(renderer,nullptr);
        check(image);
        const bool fit=image->w==pw && image->h==ph;
        const bool ok=fit && SDL_ConvertPixels(pw,ph,image->format,image->pixels,image->pitch,SDL_PIXELFORMAT_RGBA32,data,pw*4);
        SDL_DestroySurface(image);
        if(!fit) throw std::runtime_error("Renderer size changed during readback");
        check(ok);
    }
#ifdef PETAFAB_GLES
    static void upload(GLuint texture,int width,int height,void* pixels,size_t len,bool mip) {
        if(width<=0 || height<=0 || !pixels || size_t(width)*height*4!=len)
            throw std::runtime_error("Invalid RGBA upload");
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,mip?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        if(mip) glGenerateMipmap(GL_TEXTURE_2D);
    }
    GLint location(const string& name) {
        auto [it,added]=locations.try_emplace(name);
        if(added) it->second=glGetUniformLocation(background,name.c_str());
        return it->second;
    }
    void draw(const Json& packet) {
        glViewport(0,0,pw,ph);
        glDisable(GL_BLEND);
        {
            glUseProgram(background);
            int slot=0;
            for(auto& binding:packet.at("samplers")) {
                glActiveTexture(GL_TEXTURE0+slot);
                glBindTexture(GL_TEXTURE_2D,textures.at(binding.at("texture").get<size_t>()));
                glUniform1i(location(binding.at("uniform")),slot++);
            }
            for(auto& [name,v]:packet.at("uniforms").items()) {
                auto loc=location(name);
                switch(v.size()) {
                    case 1: glUniform1f(loc,v[0]); break;
                    case 2: glUniform2f(loc,v[0],v[1]); break;
                    case 3: glUniform3f(loc,v[0],v[1],v[2]); break;
                    case 4: glUniform4f(loc,v[0],v[1],v[2],v[3]); break;
                    default: throw std::runtime_error("Unsupported uniform "+name);
                }
            }
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(composite);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,overlay);
        glDrawArrays(GL_TRIANGLES,0,3);
        if(glGetError()!=GL_NO_ERROR) throw std::runtime_error("GLES submission failed");
    }
#endif
    Json poll(bool wait) {
        SDL_Event e;
        while(wait?SDL_WaitEvent(&e):SDL_PollEvent(&e)) {
            if(e.type==wakeId) return nullptr;
            const auto mods=SDL_GetModState();
            Json r={{"shift",bool(mods&SDL_KMOD_SHIFT)},{"ctrl",bool(mods&SDL_KMOD_CTRL)},
                    {"alt",bool(mods&SDL_KMOD_ALT)},{"meta",bool(mods&SDL_KMOD_GUI)}};
            switch(e.type) {
                case SDL_EVENT_RENDER_DEVICE_RESET:
                    if(surface) SDL_DestroyTexture(surface);
                    surface=nullptr;
                    return {{"op","resume"}};
                case SDL_EVENT_TERMINATING:
                case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return {{"op","quit"}};
                case SDL_EVENT_WILL_ENTER_BACKGROUND: case SDL_EVENT_WINDOW_MINIMIZED:
                    primary.reset(); pressure.clear();
                    return {{"op","suspend"}};
                case SDL_EVENT_DID_ENTER_FOREGROUND: case SDL_EVENT_WINDOW_RESTORED:
                    return {{"op","resume"}};
                case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED: case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                case SDL_EVENT_WINDOW_RESIZED: case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                    return size();
                case SDL_EVENT_WINDOW_FOCUS_LOST: primary.reset(); pressure.clear(); return {{"op","cancel"}};
                case SDL_EVENT_WINDOW_EXPOSED: return {{"op","resume"}};
                case SDL_EVENT_WINDOW_MOUSE_LEAVE: return {{"op","leave"}};
                case SDL_EVENT_WINDOW_MOUSE_ENTER: return {{"op","enter"}};
                case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
                    r["op"]=e.button.down?"down":"up";
                    r["device"]="mouse";
                    r["x"]=e.button.x; r["y"]=e.button.y;
                    r["buttons"]=SDL_GetMouseState(nullptr,nullptr);
                    r["other"]=e.button.button!=SDL_BUTTON_LEFT;
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    r["op"]="move"; r["device"]="mouse";
                    r["x"]=e.motion.x; r["y"]=e.motion.y;
                    r["buttons"]=e.motion.state;
                    break;
                case SDL_EVENT_MOUSE_WHEEL: {
                    double dy=e.wheel.y*(e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?48:-48);
                    r["op"]="wheel"; r["x"]=std::max(0.,dy); r["y"]=std::max(0.,-dy);
                    r["key"]="0";
                    break;
                }
                case SDL_EVENT_PEN_PROXIMITY_OUT:
                    pressure.erase(e.pproximity.which);
                    r["op"]="leave"; r["device"]="pen"; r["pointer"]=std::to_string(e.pproximity.which);
                    break;
                case SDL_EVENT_PEN_AXIS:
                    if(e.paxis.axis!=SDL_PEN_AXIS_PRESSURE) continue;
                    pressure[e.paxis.which]=e.paxis.value;
                    r["op"]="move"; r["device"]="pen"; r["pointer"]=std::to_string(e.paxis.which);
                    r["x"]=e.paxis.x; r["y"]=e.paxis.y; r["pressure"]=e.paxis.value;
                    r["buttons"]=e.paxis.pen_state&0x3fu;
                    break;
                case SDL_EVENT_PEN_MOTION:
                    r["op"]="move"; r["device"]="pen"; r["pointer"]=std::to_string(e.pmotion.which);
                    r["x"]=e.pmotion.x; r["y"]=e.pmotion.y; r["pressure"]=pressure[e.pmotion.which];
                    r["buttons"]=e.pmotion.pen_state&0x3fu;
                    break;
                case SDL_EVENT_PEN_DOWN: case SDL_EVENT_PEN_UP:
                    r["op"]=e.type==SDL_EVENT_PEN_DOWN?"down":"up";
                    r["device"]="pen"; r["pointer"]=std::to_string(e.ptouch.which);
                    r["x"]=e.ptouch.x; r["y"]=e.ptouch.y; r["pressure"]=pressure[e.ptouch.which];
                    r["buttons"]=e.ptouch.pen_state&0x3fu;
                    break;
                case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION:
                case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED: {
                    const auto& f=e.tfinger;
                    if(e.type==SDL_EVENT_FINGER_DOWN && !primary) primary=f.fingerID;
                    r["op"]=e.type==SDL_EVENT_FINGER_DOWN?"down":e.type==SDL_EVENT_FINGER_MOTION?"move":
                        e.type==SDL_EVENT_FINGER_UP?"up":"cancel";
                    r["device"]="touch"; r["pointer"]=std::to_string(f.fingerID);
                    r["x"]=f.x*w; r["y"]=f.y*h; r["pressure"]=f.pressure;
                    const bool release=e.type==SDL_EVENT_FINGER_UP || e.type==SDL_EVENT_FINGER_CANCELED;
                    r["secondary"]=primary!=f.fingerID;
                    r["buttons"]=release?0:1;
                    if(release && primary==f.fingerID) primary.reset();
                    break;
                }
                case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: {
                    static const std::unordered_map<SDL_Keycode,string> keys={
                        {SDLK_UP,"ArrowUp"},{SDLK_DOWN,"ArrowDown"},{SDLK_LEFT,"ArrowLeft"},{SDLK_RIGHT,"ArrowRight"},
                        {SDLK_PAGEUP,"PageUp"},{SDLK_PAGEDOWN,"PageDown"},{SDLK_RETURN,"Enter"},
                        {SDLK_DELETE,"Delete"},{SDLK_BACKSPACE,"Backspace"},{SDLK_TAB,"Tab"},
                        {SDLK_HOME,"Home"},{SDLK_END,"End"},{SDLK_KP_ENTER,"Enter"},{SDLK_SPACE," "},{SDLK_ESCAPE,"Escape"}};
                    r["op"]=e.key.down?"key":"keyup"; r["device"]="keyboard";
                    r["ctrl"]=bool(e.key.mod&SDL_KMOD_CTRL);
                    r["shift"]=bool(e.key.mod&SDL_KMOD_SHIFT);
                    r["alt"]=bool(e.key.mod&SDL_KMOD_ALT);
                    r["meta"]=bool(e.key.mod&SDL_KMOD_GUI);
                    const auto k=keys.find(e.key.key);
                    if(e.key.key>=SDLK_A && e.key.key<=SDLK_Z && !(e.key.mod&SDL_KMOD_SHIFT))
                        r["key"]=string(1,char(e.key.key));
                    else r["key"]=k==keys.end()?string(SDL_GetKeyName(e.key.key)):k->second;
                    break;
                }
                case SDL_EVENT_TEXT_EDITING: r["device"]="keyboard"; r["op"]="compositionupdate"; r["key"]=e.edit.text; break;
                case SDL_EVENT_TEXT_INPUT: r["device"]="keyboard"; r["op"]="beforeinput"; r["key"]=e.text.text; break;
                default: continue;
            }
            return r;
        }
        return nullptr;
    }

    Json run(const Json& args,void* data,size_t length) {
        const string op=args.at("op");
        if(op=="open") {
            if(initialized) throw std::runtime_error("SDL device already open");
            try {return open(args);}
            catch(...) {close(); throw;}
        }
        if(op=="close") {close();return nullptr;}
        // A paired terminal runs its transport on a worker. This is the only
        // cross-thread operation: no window, renderer or JS reference crosses.
        if(op=="wake") {
            SDL_Event event{};
            event.type=args.at("id");
            if(event.type<SDL_EVENT_USER) throw std::runtime_error("Invalid wake event");
            check(SDL_PushEvent(&event));
            return nullptr;
        }
        if(!window) throw std::runtime_error("No active window");
        if(op=="wakeId") {
            if(!wakeId) wakeId=SDL_RegisterEvents(1);
            check(wakeId!=0);
            return wakeId;
        }
        if(op=="poll") return poll(args.at("wait"));
        if(op=="draw" && renderer) presentSurface(data,length);
        else if(op=="swap" && renderer) check(SDL_RenderPresent(renderer));
#ifdef PETAFAB_GLES
        else if(op=="texture" && context) upload(textures.at(args.at("index").get<size_t>()),args.at("w"),args.at("h"),data,length,true);
        else if(op=="draw" && context) {
            if(data) upload(overlay,pw,ph,data,length,false);
            draw(args);
        }
        else if(op=="swap") check(SDL_GL_SwapWindow(window));
#endif
        else if(op=="read") {
            if(length!=size_t(pw)*ph*4 || !data) throw std::runtime_error("Invalid readback size");
            if(renderer) readSurface(data);
#ifdef PETAFAB_GLES
            else glReadPixels(0,0,pw,ph,GL_RGBA,GL_UNSIGNED_BYTE,data);
#endif
        }
        else if(op=="fullscreen") check(SDL_SetWindowFullscreen(window,args.at("value")));
        else if(op=="capture") SDL_CaptureMouse(args.at("value"));
        else if(op=="text") {
            if(args.at("value")) {
                SDL_Rect rect{args.at("x"),args.at("y"),args.at("w"),args.at("h")};
                SDL_SetTextInputArea(window,&rect,0);
                if(!SDL_TextInputActive(window)) check(SDL_StartTextInput(window));
            } else check(SDL_StopTextInput(window));
        }
        else if(op=="clearComposition") SDL_ClearComposition(window);
        else if(op=="copy") check(SDL_SetClipboardText(args.at("value").get<string>().c_str()));
        else if(op=="paste") {
            char* text=SDL_GetClipboardText();
            if(!text) throw std::runtime_error(SDL_GetError());
            string result(text);
            SDL_free(text);
            return result;
        }
        else if(op=="cursor") {
            const string id=args.at("value");
            SDL_Cursor* next=SDL_CreateSystemCursor(id=="pointer"?SDL_SYSTEM_CURSOR_POINTER:
                id=="crosshair"?SDL_SYSTEM_CURSOR_CROSSHAIR:id=="text"?SDL_SYSTEM_CURSOR_TEXT:
                id=="ns-resize"?SDL_SYSTEM_CURSOR_NS_RESIZE:SDL_SYSTEM_CURSOR_DEFAULT);
            if(next) {
                SDL_SetCursor(next);
                if(cursor) SDL_DestroyCursor(cursor);
                cursor=next;
            }
        }
        else throw std::runtime_error("Unknown device request "+op);
        return nullptr;
    }
};

static napi_value invoke(napi_env env,napi_callback_info info) {
    size_t count=2,n=0,len=0;
    napi_value argv[2],result;
    void *pixels=nullptr,*device=nullptr;
    napi_get_cb_info(env,info,&count,argv,nullptr,&device);
    try {
        if(!count || napi_get_value_string_utf8(env,argv[0],nullptr,0,&n)!=napi_ok)
            throw std::runtime_error("Expected JSON device request");
        string input(n,'\0');
        napi_get_value_string_utf8(env,argv[0],input.data(),n+1,&n);
        if(count==2 && napi_get_buffer_info(env,argv[1],&pixels,&len)!=napi_ok)
            throw std::runtime_error("Expected RGBA buffer");
        auto reply=static_cast<Device*>(device)->run(Json::parse(input),pixels,len);
        string output=reply.dump();
        napi_create_string_utf8(env,output.c_str(),output.size(),&result);
        return result;
    } catch(const std::exception& error) {
        napi_throw_error(env,nullptr,error.what());
        return nullptr;
    }
}
NAPI_MODULE_INIT() {
    auto* device=new Device;
    napi_add_env_cleanup_hook(env,[](void* ptr){delete static_cast<Device*>(ptr);},device);
    napi_value fn;
    napi_create_function(env,"device",NAPI_AUTO_LENGTH,invoke,device,&fn);
    return fn;
}
