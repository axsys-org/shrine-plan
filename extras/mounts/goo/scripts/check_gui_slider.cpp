#ifdef GOO_SLIDER_FIXTURE
#include <cstdint>
#include "scene_items.hpp"
#include <fstream>
using namespace goo_scene;
static std::vector<Item> controls;
extern "C" void *goo_window_open(int,size_t json,size_t item,std::uint32_t) {
    if (json!=sizeof(Json) || item!=sizeof(Item)) return nullptr;
    Json data;
    std::ifstream(getenv("GOO_FIXTURE"))>>data;
    for (auto &record:data) if (!decode_item(record,controls.emplace_back())) return nullptr;
    return &controls;
}
extern "C" bool goo_window_step(void*,const Json *event,Json *out,std::vector<Item> *items,std::vector<ScrollPane>*,Item*,size_t) {
    if (event->at("type")=="activate") {
        bool found=false;
        auto &drafts=event->at("drafts");
        for (auto &i:controls) {
            if(i.kind=="button" && event->at("id")==i.id)found=true;
            if(drafts.contains(i.id))i.value=drafts.at(i.id);
        }
        if(!found)return false;
        std::ofstream(getenv("GOO_RECEIPTS"),std::ios::app)<<drafts<<std::endl;
    }else if(event->at("type")!="viewport")return false;
    *items=controls;
    *out={{"draftBatchVersion",1},{"draftsApplied",true}};
    return true;
}
extern "C" void goo_window_close(void*){controls.clear();}
#else
// Replay the same SDL events the native renderer receives, without a display server.
#include "scene.hpp"
#include <cassert>
#include <iostream>

static void check_text_invalidation()
{
    goo_scene::View view;
    view.batch_drafts = true;
    goo_scene::Item field{};
    field.kind = "input";
    field.id = "field";
    field.enabled = true;
    view.items.push_back(field);
    view.focus_on(&view.items.front());
    SDL_Event event{};
    bool redraw = false;
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_LSHIFT;
    assert(view.event(event, redraw) && !redraw);
    event.key.key = SDLK_W;
    assert(view.event(event, redraw) && !redraw);
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = "W";
    assert(view.event(event, redraw) && redraw && view.items.front().value == "W");
    redraw = false;
    event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_LEFT;
    assert(view.event(event, redraw) && redraw && view.caret == 0);
    redraw = false;
    assert(view.event(event, redraw) && !redraw);
    event.key.key = SDLK_DELETE;
    assert(view.event(event, redraw) && redraw && view.items.front().value.empty());
}

static void check_selection_motion()
{
    goo_scene::View view;
    goo_scene::Item item{};
    item.id = "selected";
    item.kind = "input";
    view.stable_selection_left = 13;
    view.stable_selection_right = 91;
    assert(view.latest_motion(item, 13, 0) && view.latest_motion(item, 91, 0));
    assert(!view.latest_motion(item, 12, 0) && !view.latest_motion(item, 92, 0));
    view.selection_fits = true;
    assert(view.latest_motion(item, 100, 0));
    view.preedit = "A";
    assert(!view.latest_motion(item, 50, 0));
    view.preedit.clear();
    view.selection_fits = false;
    item.kind = "textarea";
    auto& doc = view.documents.mount(item.id.c_str());
    doc.y = 5; doc.pitch = 12; doc.count = 20; doc.visible = 3;
    assert(view.latest_motion(item, 10, 28) && !view.latest_motion(item, 10, 29));
    assert(!view.latest_motion(item, 10, 4));
    item.interaction = "drag";
    item.h = 80;
    view.drag_top = 40;
    assert(!view.latest_motion(item, 0, 80));
    item.latest_drag = true;
    item.drag_bottom_edge = 16;
    // At document start the upper band has no scroll work.
    assert(view.latest_motion(item, 0, 43) && view.latest_motion(item, 0, 104));
    assert(!view.latest_motion(item, 0, 105));
    item.active_drag_edge = 1;
    assert(view.latest_motion(item, 0, 105) && !view.latest_motion(item, 0, 104));
    item.drag_top_edge = 16;
    assert(!view.latest_motion(item, 0, 55));
    item.active_drag_edge = -1;
    assert(view.latest_motion(item, 0, 55) && !view.latest_motion(item, 0, 56));
    assert(!view.latest_motion(item, 0, 105));
}

static void check_reading_preview()
{
    using namespace goo_scene;
    Json hint = {{"x",0},{"y",0},{"w",100},{"h",30},{"top",0},{"height",30},
                 {"stops",{10,20,40}},{"anchor",1},{"before","line"},{"highlight","mark"},{"fill","#bfdbfe"}};
    Json node = {{"id","reader"},{"kind","group"},{"interaction","drag"},{"textSelection",true},{"latestDrag",true},
                 {"x",50},{"y",60},{"w",100},{"h",30},{"selectionPreview",hint}};
    Item reader{};
    assert(decode_item(node, reader));
    View view;
    view.width = 200; view.height = 120;
    view.drag_left = 50; view.drag_top = 60;
    view.preview_armed = true;
    Item text{};
    text.id = "line"; text.kind = "text";
    view.items = {text, reader};
    bool dirty = false;
    assert(view.preview_move(reader,80,66,dirty) && dirty); // midpoint tie selects the right stop
    assert(view.preview->bounds.x == 70 && view.preview->bounds.w == 20 && view.preview->before == 0);
    dirty = false;
    assert(view.preview_move(reader,82,66,dirty) && !dirty);
    assert(view.preview_move(reader,59,66,dirty) && dirty);
    assert(view.preview->bounds.x == 60 && view.preview->bounds.w == 10); // reverse past the anchor
    assert(view.preview_move(reader,70,66,dirty) && view.preview->bounds.w == 0);
    assert(!view.preview_move(reader,80,91,dirty) && !view.latest_motion(reader,80,91));
    view.preview.reset();
    view.items.back().id = "mark";
    assert(!view.preview_move(reader,80,66,dirty)); // existing prepared highlight must remain authoritative
    node["selectionPreview"]["anchor"] = 3;
    assert(!decode_item(node, reader));
    node["selectionPreview"]["anchor"] = 1;
    node["selectionPreview"]["stops"] = {10,40,20};
    assert(!decode_item(node, reader));
}

static void check_radio_tab_order()
{
    goo_scene::View view;
    for (const char* id : {"before", "a", "b", "c", "after"}) {
        goo_scene::Item item{};
        item.id = id;
        item.enabled = item.id != "a";
        item.action = true;
        item.kind = item.id.size() == 1 ? "radio" : "button";
        item.group = "density";
        item.value = item.id == "c" ? "true" : "false";
        // Foil supplies the current Tab stop for each radio group.
        item.tab_entry = item.kind != "radio" || item.id == "c";
        view.items.push_back(item);
    }
    SDL_Event tab{};
    tab.type = SDL_EVENT_KEY_DOWN;
    tab.key.key = SDLK_TAB;
    bool redraw = false;
    assert(view.event(tab, redraw));
    assert(view.focus == "before");
    assert(view.event(tab, redraw));
    assert(view.focus == "c");
    assert(view.event(tab, redraw));
    assert(view.focus == "after");
    view.items[3].value = "false";
    view.items[3].tab_entry = false;
    view.items[2].tab_entry = true;
    tab.key.mod = SDL_KMOD_SHIFT;
    assert(view.event(tab, redraw));
    assert(view.focus == "b");
    assert(view.event(tab, redraw));
    assert(view.focus == "before");
}

int main()
{
    check_selection_motion();
    check_reading_preview();
    check_radio_tab_order();
    check_text_invalidation();
    goo_scene::Json scene;
    std::cin >> scene;
    goo_scene::View view;
    view.width = view.height = 480;
    view.batch_drafts = true;
    for (const auto& node : scene) {
        goo_scene::Item item{};
        assert(goo_scene::decode_item(node, item));
        view.items.push_back(std::move(item));
    }
    view.compile_display();
    auto& slider = view.items.at(1);
    assert(slider.maximum == 12 && slider.value.empty());
    bool redraw = false;
    auto key = [&](SDL_Keycode code) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = code;
        assert(view.event(e, redraw));
    };
    auto point = [&](SDL_EventType type, float x, float y, Uint8 button = SDL_BUTTON_LEFT) {
        SDL_Event e{};
        e.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) {
            e.motion.x = x; e.motion.y = y; e.motion.state = SDL_BUTTON_LMASK;
        } else {
            e.button.x = x; e.button.y = y; e.button.button = button;
        }
        assert(view.event(e, redraw));
    };
    key(SDLK_TAB);
    assert(view.focus == slider.id);
    key(SDLK_HOME);
    assert(slider.value == "0" && slider.dirty);
    key(SDLK_END); key(SDLK_RIGHT);
    assert(slider.value == "12");
    key(SDLK_DOWN); key(SDLK_LEFT);
    assert(slider.value == "10");
    key(SDLK_DELETE);
    assert(slider.value.empty());
    key(SDLK_RETURN); // A slider never dispatches its own action.
    float y = slider.y + slider.h / 2;
    point(SDL_EVENT_MOUSE_BUTTON_DOWN, slider.x + slider.w / 2, y);
    assert(slider.value == "6");
    redraw = false;
    point(SDL_EVENT_MOUSE_MOTION, slider.x + slider.w / 2 + 1, y);
    assert(slider.value == "6" && !redraw);
    point(SDL_EVENT_MOUSE_MOTION, slider.x + slider.w + 100, y + slider.h);
    assert(slider.value == "12");
    point(SDL_EVENT_MOUSE_BUTTON_UP, slider.x, y + slider.h);
    assert(slider.value == "0");
    point(SDL_EVENT_MOUSE_BUTTON_DOWN, slider.x, y, SDL_BUTTON_RIGHT);
    assert(slider.value.empty());
    slider.rtl = true;
    point(SDL_EVENT_MOUSE_BUTTON_DOWN, slider.x, y);
    assert(slider.value == "12");
    key(SDLK_RIGHT);
    assert(slider.value == "11");
    view.inputs_locked = true;
    key(SDLK_DELETE);
    assert(slider.value == "11");
    view.inputs_locked = false;
    view.focus.clear();
    slider.enabled = false;
    view.compile_display();
    key(SDLK_TAB);
    assert(view.focus == view.items.at(2).id);
    point(SDL_EVENT_MOUSE_BUTTON_DOWN, slider.x, y);
    assert(view.focus.empty() && slider.value == "11");
    auto& box = view.items.at(4);
    auto& toggle = view.items.at(5);
    assert(box.kind == "checkbox" && box.value == "false" && toggle.kind == "switch" && toggle.value == "true");
    auto space_up = [&] {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_UP;
        e.key.key = SDLK_SPACE;
        assert(view.event(e, redraw));
    };
    view.focus_on(&box);
    key(SDLK_SPACE); key(SDLK_SPACE);
    assert(box.value == "false");
    space_up(); space_up();
    assert(box.value == "true" && box.dirty);
    key(SDLK_RETURN);
    assert(box.value == "true");
    key(SDLK_SPACE); key(SDLK_TAB); space_up();
    assert(box.value == "true" && toggle.value == "true" && view.focus == toggle.id);
    point(SDL_EVENT_MOUSE_BUTTON_DOWN, toggle.x + 1, toggle.y + 1);
    point(SDL_EVENT_MOUSE_BUTTON_UP, toggle.x - 10, toggle.y - 10);
    assert(toggle.value == "true");
    point(SDL_EVENT_MOUSE_BUTTON_DOWN, toggle.x + 1, toggle.y + 1);
    point(SDL_EVENT_MOUSE_BUTTON_UP, toggle.x + 1, toggle.y + 1);
    assert(toggle.value == "false" && toggle.dirty);
    box.enabled = false;
    view.compile_display();
    point(SDL_EVENT_MOUSE_BUTTON_DOWN, box.x + 1, box.y + 1);
    point(SDL_EVENT_MOUSE_BUTTON_UP, box.x + 1, box.y + 1);
    assert(view.focus.empty() && box.value == "true");
}

#endif
