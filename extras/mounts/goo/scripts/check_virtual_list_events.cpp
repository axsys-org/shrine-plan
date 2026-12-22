// Standalone SDL scene regression. A typed fixture supplies only the mounted page.
#include "scene.hpp"
#include <cassert>

using goo_scene::Json;

struct Fixture {
    std::vector<goo_scene::Item> items;
    std::vector<goo_scene::ScrollPane> panes;
    Json last;
    explicit Fixture(goo_scene::View &v){
        v.width=v.height=320;
        v.workspace=this;
        v.workspace_step=[](void *p,const Json *event,Json *out,decltype(items)*next,decltype(panes)*scroll,goo_scene::Item*,size_t) {
            auto &f=*static_cast<Fixture*>(p);
            f.last=*event;
            *out={{"draftBatchVersion",1},{"draftsApplied",true}};
            *next=f.items;*scroll=f.panes;
            return true;
        };
    }
    Json sent(){assert(!last.empty());return std::exchange(last,Json());}
};

// Feed the native consumer the queue that would otherwise produce one stale frame per notch.
static SDL_Event wheel_at(float amount)
{
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.windowID = 1;
    e.wheel.which = 1;
    e.wheel.mouse_x = e.wheel.mouse_y = 10;
    e.wheel.y = amount;
    return e;
}

static void check_wheel_queue()
{
    auto first = wheel_at(-.25f);
    // Verify fractional deltas, both direction conventions, and every stream boundary.
    for (int boundary=0; boundary<8; ++boundary) {
        auto delta = first;
        auto stop = first;
        switch (boundary) {
        case 0: stop.wheel.y = .25f; break;
        case 1: stop.wheel.which = 2; break;
        case 2: stop.wheel.windowID = 2; break;
        case 3: stop.wheel.mouse_x = 9; break;
        case 4: stop.wheel.direction = SDL_MOUSEWHEEL_FLIPPED; break;
        case 5: stop.wheel.x = 1; break;
        case 6: stop.type = SDL_EVENT_KEY_DOWN; stop.key.key = SDLK_LCTRL; break;
        case 7: stop.type = SDL_EVENT_MOUSE_BUTTON_UP; break;
        }
        assert(SDL_PushEvent(&delta) && SDL_PushEvent(&stop));
        assert(goo_scene::View::wheel_target(first.wheel,.25,1.125,20,3,true)==2.625);
        SDL_Event next{};
        assert(SDL_PeepEvents(&next,1,SDL_GETEVENT,SDL_EVENT_FIRST,SDL_EVENT_LAST)==1 && next.type==stop.type);
    }
    auto flipped = wheel_at(.25f);
    flipped.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    assert(SDL_PushEvent(&flipped));
    assert(goo_scene::View::wheel_target(flipped.wheel,.25,1.125,20,3,true)==2.625);
    goo_scene::View local;
    goo_scene::Item field{};
    field.id="doc"; field.kind="textarea"; field.enabled=field.action=true; field.w=field.h=100;
    local.items.push_back(field);
    local.width=local.height=100;
    local.compile_display();
    auto& doc=local.documents.mount("doc");
    doc.count=16; doc.visible=2;
    auto step=wheel_at(-.25f);
    for (int n=0;n<4;++n) assert(SDL_PushEvent(&step));
    bool redraw=false;
    assert(local.event(step,redraw,true) && redraw && doc.first==4 && doc.wheel_remainder==-.25f);
    assert(!SDL_HasEvent(SDL_EVENT_MOUSE_WHEEL));

    // Consume the last notch needed at a child's edge, then route the next notch
    // through the ordinary hit test so the containing pane gets exactly its delta.
    goo_scene::View view;
    Fixture sample(view);
    auto sent=[&]{return sample.sent();};
    auto stage=[&](int parent,int child,bool batch) {
        sample.panes={{"outer",{0,0,100,100},parent,50,6},{"child",{0,0,100,100},child,100,4,0,0,false,batch}};
    };
    auto notch=wheel_at(-1);
    stage(0,92,true); assert(view.request({{"type","viewport"}})); sent();
    assert(SDL_PushEvent(&notch) && SDL_PushEvent(&notch));
    stage(0,100,true); redraw=false;
    assert(view.event(notch,redraw,true) && redraw && sent()["offset"]==100);
    SDL_Event queued{};
    assert(SDL_PeepEvents(&queued,1,SDL_GETEVENT,SDL_EVENT_FIRST,SDL_EVENT_LAST)==1);
    stage(6,100,false); redraw=false;
    assert(view.event(queued,redraw,true) && redraw);
    auto outer=sent(); assert(outer["id"]=="outer" && outer["offset"]==6);
    auto up=wheel_at(1);
    assert(SDL_PushEvent(&up));
    stage(6,96,false); assert(view.event(up,redraw,true) && sent()["offset"]==96);
    assert(SDL_PeepEvents(&queued,1,SDL_GETEVENT,SDL_EVENT_FIRST,SDL_EVENT_LAST)==1 && queued.wheel.y==1);
}

static void check_editor_page_keys()
{
    goo_scene::View view;
    Fixture sample(view);
    view.panes.push_back({"list",{0,0,240,120},0,1000,24});
    auto &field=view.items.emplace_back();
    field.id="editor"; field.kind="input"; field.enabled=true; field.value="abc";
    view.focus_on(&field);
    view.anchor=view.caret=0;
    SDL_Event event{};
    event.type=SDL_EVENT_KEY_DOWN;
    event.key.key=SDLK_PAGEDOWN;
    bool redraw=false;
    // The only pane is unrelated to this field.
    assert(view.event(event,redraw) && sample.last.empty() && view.caret==0);
    // A multiline editor inside the pane consumes the same key locally.
    field.pane="list"; field.kind="textarea"; field.value="a\nb\nc";
    auto &doc=view.documents.mount(field.id.c_str());
    doc.begin(int(field.value.size()),200,false);
    doc.visible=2;
    for(int i=0; i<doc.length; ++i) doc.push(i,i+1,field.value[i],10,true,true,false);
    redraw=false;
    assert(view.event(event,redraw) && redraw && sample.last.empty() && view.caret==4);
}

int main()
{
    assert(SDL_Init(SDL_INIT_EVENTS));
    check_wheel_queue();
    check_editor_page_keys();
    goo_scene::View view;
    Fixture sample(view);
    auto sent=[&]{return sample.sent();};
    auto stage=[&](int offset,bool present){
        sample.panes.clear();
        sample.items.clear();
        if(!present)return;
        sample.panes.push_back({"notes:life-1",{12,12,220,240},offset,1000,24});
        auto &i=sample.items.emplace_back();
        i.id=offset?"row-six":"row-one";i.kind="input";i.enabled=true;
        i.pane="notes:life-1";i.value=offset?"six":"AXD";i.w=200;i.h=90;
        i.clip=goo_scene::Rect{20,0,175,48};
    };
    auto key = [&](SDL_Keycode code) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = code;
        bool dirty = false;
        assert(view.event(event,dirty) && dirty);
    };
    auto text = [&](const char* s) {
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = s;
        bool dirty = false;
        assert(view.event(event,dirty) && dirty);
    };
    auto wheel = [&](float x, float y, float delta, bool dirty_expected) {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.mouse_x = x;
        event.wheel.mouse_y = y;
        event.wheel.y = delta;
        bool dirty = false;
        assert(view.event(event,dirty) && dirty == dirty_expected);
    };
    stage(0,true);
    assert(view.request({{"type","viewport"}}));
    assert(!sent().contains("focus"));
    assert(!view.hit(19,15) && !view.hit(20,11) && view.hit(20,12) && !view.hit(20,48));
    view.focus_on(view.hit(20,12));
    view.anchor = 1; view.caret = 2;
    text("B");
    view.caret = 1; view.anchor = 2;
    stage(240,true);
    key(SDLK_PAGEDOWN);
    auto outgoing = sent();
    assert(outgoing["focus"] == "row-one" && outgoing["offset"] == 240 && outgoing["drafts"]["row-one"] == "ABD");
    assert(view.parked && view.focused()->id == "row-one" && view.anchor == 2 && view.caret == 1);
    text("X");
    stage(0,true);
    key(SDLK_PAGEUP);
    outgoing = sent();
    assert(outgoing["focus"] == "row-one" && outgoing["offset"] == 0 && outgoing["drafts"]["row-one"] == "AXD");
    assert(!view.parked && view.focused()->value == "AXD" && view.anchor == 2 && view.caret == 2);
    wheel(11,15,-1,false);
    wheel(20,15,1,false);
    stage(12,true);
    wheel(20,15,-.5f,true);
    assert(sent()["offset"] == 12 && view.parked);
    text("Y");
    key(SDLK_TAB);
    assert(view.focus == "row-six" && !view.parked);
    stage(0,true);
    key(SDLK_PAGEUP);
    outgoing = sent();
    assert(outgoing["focus"] == "row-six" && outgoing["drafts"]["row-one"] == "AXYD");
    stage(0,false);
    assert(view.request({{"type","viewport"}}));
    sent();
    assert(view.focus.empty() && !view.parked && view.panes.empty());
}
