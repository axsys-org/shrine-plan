#pragma once
#include "xdg-shell-client-protocol.h"
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>

// Wayland owns the implicit pointer grab. Foil owns gestures and hit testing.
struct Window {
    wl_display* display = nullptr;
    wl_surface* surface = nullptr;
    int width = 1280, height = 800;
    bool closed = false, dirty = true, multiplePointers = false;
    std::function<void(std::string,int,int,std::string)> event;

    Window() = default;
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void open(const char* title) {
        display = wl_display_connect(nullptr);
        if (!display) throw std::runtime_error("Cannot connect to Wayland");
        static const wl_registry_listener globals = {
            [](void* p, wl_registry* r, uint32_t id, const char* name, uint32_t version) {
                auto& w = self(p);
                if (!std::strcmp(name,"wl_compositor"))
                    w.compositor = (wl_compositor*) wl_registry_bind(r,id,&wl_compositor_interface,1);
                if (!std::strcmp(name,"xdg_wm_base"))
                    w.shell = (xdg_wm_base*) wl_registry_bind(r,id,&xdg_wm_base_interface,1);
                if (!std::strcmp(name,"wl_shm"))
                    w.shm = (wl_shm*) wl_registry_bind(r,id,&wl_shm_interface,1);
                if (!std::strcmp(name,"wl_seat") && !w.seat && version >= 3) {
                    w.seatId = id;
                    w.seat = (wl_seat*) wl_registry_bind(r,id,&wl_seat_interface,3);
                    static const wl_seat_listener listener = {
                        [](void* p,wl_seat*,uint32_t caps){ self(p).devices(caps); },
                        [](void*,wl_seat*,const char*){}
                    };
                    wl_seat_add_listener(w.seat,&listener,p);
                }
            },
            [](void* p,wl_registry*,uint32_t id) {
                auto& w = self(p);
                if (w.seat && id == w.seatId) {
                    w.devices(0);
                    wl_seat_destroy(w.seat);
                    w.seat = nullptr;
                }
            }
        };
        registry = wl_display_get_registry(display);
        wl_registry_add_listener(registry,&globals,this);
        if (wl_display_roundtrip(display) < 0 || !compositor || !shell)
            throw std::runtime_error("Wayland xdg-shell unavailable");

        static const xdg_wm_base_listener ping = {
            [](void*,xdg_wm_base* wm,uint32_t serial){ xdg_wm_base_pong(wm,serial); }
        };
        static const xdg_surface_listener configure = {
            [](void* p,xdg_surface* s,uint32_t serial) {
                xdg_surface_ack_configure(s,serial);
                auto& w = self(p);
                if (w.nextW != w.width || w.nextH != w.height) {
                    w.width = w.nextW;
                    w.height = w.nextH;
                    w.emit("resize",w.width,w.height);
                }
                w.configured = true;
            }
        };
        static const xdg_toplevel_listener top = [] {
            xdg_toplevel_listener l{};
            l.configure = [](void* p,xdg_toplevel*,int32_t x,int32_t y,wl_array*) {
                auto& w = self(p);
                w.nextW = x > 0 ? x : w.width;
                w.nextH = y > 0 ? y : w.height;
            };
            l.close = [](void* p,xdg_toplevel*){ self(p).closed = true; };
            return l;
        }();
        xdg_wm_base_add_listener(shell,&ping,this);
        surface = wl_compositor_create_surface(compositor);
        frame = xdg_wm_base_get_xdg_surface(shell,surface);
        xdg_surface_add_listener(frame,&configure,this);
        toplevel = xdg_surface_get_toplevel(frame);
        xdg_toplevel_add_listener(toplevel,&top,this);
        xdg_toplevel_set_title(toplevel,title);
        xdg_toplevel_set_app_id(toplevel,"petafab");
        wl_surface_commit(surface);
        while (!configured && !closed)
            if (wl_display_dispatch(display) < 0) throw std::runtime_error("Wayland configure failed");
    }

    // A Vulkan presentation queue can have read our events already.
    void poll(int timeout_ms) {
        while (wl_display_prepare_read(display) != 0) {
            if (wl_display_dispatch_pending(display) < 0) { closed = true; return; }
            timeout_ms = 0;
        }
        pollfd fd{wl_display_get_fd(display),POLLIN,0};
        if (wl_display_flush(display) < 0) {
            if (errno == EAGAIN) fd.events |= POLLOUT;
            else { wl_display_cancel_read(display); closed = true; return; }
        }
        int ready = ::poll(&fd,1,timeout_ms);
        if (ready > 0 && (fd.revents & POLLIN)) {
            if (wl_display_read_events(display) < 0 || wl_display_dispatch_pending(display) < 0)
                closed = true;
        } else {
            wl_display_cancel_read(display);
            if ((ready < 0 && errno != EINTR) || (fd.revents & (POLLHUP|POLLERR|POLLNVAL)))
                closed = true;
        }
    }

    void cursor(const std::string& name) {
        if (name == shape) return;
        shape = name;
        applyCursor();
    }

    ~Window() {
        event = {};
        devices(0);
        if (context) xkb_context_unref(context);
        if (cursorSurface) wl_surface_destroy(cursorSurface);
        if (theme) wl_cursor_theme_destroy(theme);
        if (seat) wl_seat_destroy(seat);
        if (shm) wl_shm_destroy(shm);
        if (toplevel) xdg_toplevel_destroy(toplevel);
        if (frame) xdg_surface_destroy(frame);
        if (surface) wl_surface_destroy(surface);
        if (shell) xdg_wm_base_destroy(shell);
        if (compositor) wl_compositor_destroy(compositor);
        if (registry) wl_registry_destroy(registry);
        if (display) wl_display_disconnect(display);
    }

    std::string flags(const std::string& op,const std::string& key) const {
        std::string bits = "00000000";
        if (keys) {
            const char* mods[] = {XKB_MOD_NAME_SHIFT,XKB_MOD_NAME_CTRL,XKB_MOD_NAME_ALT,XKB_MOD_NAME_LOGO};
            for (int i=0; i<4; ++i)
                if (xkb_state_mod_name_is_active(keys,mods[i],XKB_STATE_MODS_EFFECTIVE) > 0) bits[i+2] = '1';
        }
        if (op == "key" || op == "keyup") return bits + "|keyboard||0|0";
        if (key.compare(0,5,"touch") == 0) {
            if (key != primary) bits[6] = '1';
            return bits + "|touch|" + key + ((op == "up" || op == "cancel") ? "|0|0" : "|500|1");
        }
        if (key == "1") return bits + (pressed ? "|mouse|1|500|1" : "|mouse|1|0|0");
        return bits + "|||0|0";
    }

private:
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    xdg_wm_base* shell = nullptr;
    xdg_surface* frame = nullptr;
    xdg_toplevel* toplevel = nullptr;
    int nextW = width, nextH = height;
    bool configured = false;
    wl_shm* shm = nullptr;
    wl_cursor_theme* theme = nullptr;
    wl_surface* cursorSurface = nullptr;
    std::string shape = "default";
    wl_seat* seat = nullptr;
    wl_pointer* pointer = nullptr;
    wl_keyboard* keyboard = nullptr;
    wl_touch* touch = nullptr;
    uint32_t seatId = 0, serial = 0;
    int x = 0, y = 0;
    std::map<int32_t,std::pair<int,int>> contacts;
    std::string primary;
    bool pressed = false, focused = false;
    int wheelRemainder = 0;
    xkb_context* context = nullptr;
    xkb_state* keys = nullptr;

    static Window& self(void* p) { return *static_cast<Window*>(p); }
    void emit(const char* op,int a,int b,const std::string& key = "") {
        if (event) event(op,a,b,key);
    }
    void applyCursor() {
        if (!serial || !pointer || !shm) return;
        if (shape == "none") {
            wl_pointer_set_cursor(pointer,serial,nullptr,0,0);
            return;
        }
        if (!theme) {
            const char* size = std::getenv("XCURSOR_SIZE");
            int pixels = size ? std::atoi(size) : 24;
            theme = wl_cursor_theme_load(std::getenv("XCURSOR_THEME"),pixels > 0 && pixels <= 512 ? pixels : 24,shm);
        }
        if (!theme) return;
        auto c = wl_cursor_theme_get_cursor(theme,shape.c_str());
        if (!c) c = wl_cursor_theme_get_cursor(theme,shape == "pointer" ? "hand2" : "left_ptr");
        if (!c || !c->image_count) return;
        auto image = c->images[0];
        if (!cursorSurface) cursorSurface = wl_compositor_create_surface(compositor);
        wl_pointer_set_cursor(pointer,serial,cursorSurface,image->hotspot_x,image->hotspot_y);
        wl_surface_attach(cursorSurface,wl_cursor_image_get_buffer(image),0,0);
        wl_surface_damage(cursorSurface,0,0,image->width,image->height);
        wl_surface_commit(cursorSurface);
    }
    void motion(wl_fixed_t a,wl_fixed_t b) {
        x = wl_fixed_to_int(a);
        y = wl_fixed_to_int(b);
        emit("move",x,y,"1");
    }
    void leave() {
        if (!serial) return;
        serial = 0;
        wheelRemainder = 0;
        if (pressed) { pressed = false; emit("cancel",x,y,"1"); }
        emit("leave",x,y,"1");
    }
    void contact(int32_t id,wl_fixed_t a,wl_fixed_t b,bool down) {
        if (down && !multiplePointers && !contacts.empty()) return;
        auto it = contacts.find(id);
        if (down == (it != contacts.end())) return; // Duplicate press or motion after cancellation.
        auto key = "touch"+std::to_string(id);
        if (contacts.empty()) primary = key;
        int px = wl_fixed_to_int(a), py = wl_fixed_to_int(b);
        contacts.insert_or_assign(id,std::pair{px,py});
        emit(down ? "down" : "move",px,py,key);
    }
    void release(int32_t id,const char* op) {
        auto point = contacts.extract(id);
        if (!point) return;
        auto key = "touch"+std::to_string(id);
        emit(op,point.mapped().first,point.mapped().second,key);
        if (primary == key) primary.clear();
    }
    void cancelTouches() {
        while (!contacts.empty()) release(contacts.begin()->first,"cancel");
    }
    void keymap(uint32_t format,int fd,uint32_t size) {
        xkb_state_unref(keys);
        keys = nullptr;
        void* data = mmap(nullptr,size,PROT_READ,MAP_PRIVATE,fd,0);
        close(fd);
        if (data == MAP_FAILED) return;
        if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
            if (!context) context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            if (context) {
                auto map = xkb_keymap_new_from_buffer(context,(const char*)data,size-1,
                    XKB_KEYMAP_FORMAT_TEXT_V1,XKB_KEYMAP_COMPILE_NO_FLAGS);
                if (map) {
                    keys = xkb_state_new(map);
                    xkb_keymap_unref(map);
                }
            }
        }
        munmap(data,size);
    }
    static std::string keyName(xkb_keysym_t sym) {
        switch (sym) {
            case XKB_KEY_Left: return "ArrowLeft";
            case XKB_KEY_Right: return "ArrowRight";
            case XKB_KEY_Up: return "ArrowUp";
            case XKB_KEY_Down: return "ArrowDown";
            case XKB_KEY_Page_Up: return "PageUp";
            case XKB_KEY_Page_Down: return "PageDown";
            case XKB_KEY_BackSpace: return "Backspace";
            case XKB_KEY_Delete: return "Delete";
            case XKB_KEY_Return: case XKB_KEY_KP_Enter: return "Enter";
            case XKB_KEY_Escape: return "Escape";
            case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: return "Tab";
        }
        char name[64]{};
        if (xkb_keysym_to_utf8(sym,name,sizeof(name)) <= 0)
            xkb_keysym_get_name(sym,name,sizeof(name));
        return name;
    }

    // Bind seat v3. Later protocol versions add events after these callbacks.
    void devices(uint32_t caps) {
        static const wl_pointer_listener mouse = [] {
            wl_pointer_listener l{};
            l.enter = [](void* p,wl_pointer*,uint32_t serial,wl_surface*,wl_fixed_t x,wl_fixed_t y) {
                auto& w = self(p);
                w.serial = serial;
                w.applyCursor();
                w.motion(x,y);
            };
            l.leave = [](void* p,wl_pointer*,uint32_t,wl_surface*){ self(p).leave(); };
            l.motion = [](void* p,wl_pointer*,uint32_t,wl_fixed_t x,wl_fixed_t y){ self(p).motion(x,y); };
            l.button = [](void* p,wl_pointer*,uint32_t,uint32_t,uint32_t button,uint32_t state) {
                if (button != BTN_LEFT) return;
                auto& w = self(p);
                w.pressed = state == WL_POINTER_BUTTON_STATE_PRESSED;
                w.emit(w.pressed ? "down" : "up",w.x,w.y,"1");
            };
            l.axis = [](void* p,wl_pointer*,uint32_t,uint32_t axis,wl_fixed_t value) {
                if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL) return;
                auto& w = self(p);
                int64_t total = int64_t(value) + w.wheelRemainder;
                int pixels = total / wl_fixed_from_int(1);
                w.wheelRemainder = total % wl_fixed_from_int(1);
                if (pixels) w.emit("wheel",std::max(pixels,0),std::max(-pixels,0),"0");
            };
            return l;
        }();
        static const wl_keyboard_listener kbd = [] {
            wl_keyboard_listener l{};
            l.keymap = [](void* p,wl_keyboard*,uint32_t format,int fd,uint32_t size){ self(p).keymap(format,fd,size); };
            l.enter = [](void* p,wl_keyboard*,uint32_t,wl_surface*,wl_array*){ self(p).focused = true; };
            l.leave = [](void* p,wl_keyboard*,uint32_t,wl_surface*) {
                auto& w = self(p);
                if (!w.focused) return;
                w.focused = false;
                if (w.keys) xkb_state_update_mask(w.keys,0,0,0,0,0,0);
                w.pressed = false;
                w.contacts.clear();
                w.emit("cancel",0,0);
            };
            l.key = [](void* p,wl_keyboard*,uint32_t,uint32_t,uint32_t code,uint32_t state) {
                auto& w = self(p);
                if (w.keys) w.emit(state ? "key" : "keyup",0,0,keyName(xkb_state_key_get_one_sym(w.keys,code+8)));
            };
            l.modifiers = [](void* p,wl_keyboard*,uint32_t,uint32_t d,uint32_t l,uint32_t k,uint32_t g) {
                if (auto s = self(p).keys) xkb_state_update_mask(s,d,l,k,0,0,g);
            };
            return l;
        }();
        static const wl_touch_listener screen = [] {
            wl_touch_listener l{};
            l.down = [](void* p,wl_touch*,uint32_t,uint32_t,wl_surface*,int32_t id,wl_fixed_t x,wl_fixed_t y) {
                auto& w = self(p);
                w.contact(id,x,y,true);
            };
            l.motion = [](void* p,wl_touch*,uint32_t,int32_t id,wl_fixed_t x,wl_fixed_t y) {
                self(p).contact(id,x,y,false);
            };
            l.up = [](void* p,wl_touch*,uint32_t,uint32_t,int32_t id) {
                self(p).release(id,"up");
            };
            l.frame = [](void*,wl_touch*){};
            l.cancel = [](void* p,wl_touch*){ self(p).cancelTouches(); };
            return l;
        }();
        if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) {
            pointer = wl_seat_get_pointer(seat);
            wl_pointer_add_listener(pointer,&mouse,this);
        } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && pointer) {
            leave();
            wl_pointer_release(pointer);
            pointer = nullptr;
        }
        if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !keyboard) {
            keyboard = wl_seat_get_keyboard(seat);
            wl_keyboard_add_listener(keyboard,&kbd,this);
        } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && keyboard) {
            focused = false;
            wl_keyboard_release(keyboard);
            keyboard = nullptr;
            xkb_state_unref(keys);
            keys = nullptr;
        }
        if ((caps & WL_SEAT_CAPABILITY_TOUCH) && !touch) {
            touch = wl_seat_get_touch(seat);
            wl_touch_add_listener(touch,&screen,this);
        } else if (!(caps & WL_SEAT_CAPABILITY_TOUCH) && touch) {
            cancelTouches();
            wl_touch_release(touch);
            touch = nullptr;
        }
    }
};
