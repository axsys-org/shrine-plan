// Exercise the real window driver and input consumer without opening an SDL window.
#include "scene.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

using goo_scene::Item;
using goo_scene::Json;
using goo_scene::Rect;
using goo_scene::ScrollPane;
using goo_scene::View;
using std::string;
using Frames = std::vector<Json>;

static void check(bool ok, const string &why) {
    if (!ok) throw std::runtime_error(why);
}

// A later paint-only item must not obscure a control. A clipped child wins
// only inside its clip, even when that clip straddles a spatial band.
static void display_index() {
    View view;
    view.width = 200;
    view.height = 160;
    view.items.resize(4);
    for (auto& i : view.items) {
        i.x = i.y = 0;
        i.w = i.h = 160;
        i.fill = 0x123456;
        i.stroke = -1;
        i.enabled = i.action = true;
    }
    auto& child = view.items[1];
    child.clip = Rect{8, 25, 50, 80};
    child.pressed_fill = 0xabcdef;
    view.items[2].action = false;
    view.items[3].x = 250;
    view.compile_display();
    check(view.display.count == 3, "Culled item in display list");
    for (int y = 0; y < view.height; ++y)
        check(view.hit(8, y) == &view.items[y >= 25 && y < 105], "Incorrect stacking or clip edge");
    const auto& cmd = view.display.commands[1];
    check(cmd.resolve(false, true).fill.r != cmd.base.fill.r && cmd.resolve(false, false).fill.r == cmd.base.fill.r,
          "Transient press changed retained fill");
    view.modal = child.modal = true;
    view.compile_display();
    check(!view.hit(7, 33) && view.hit(8, 33) == &child, "Modal leaked a hit");
    child.kind = "arc";
    child.clip.reset();
    child.border = 5;
    view.compile_display();
    check(!view.hit(80, 80) && view.hit(80, 2) == &child, "Arc hole or rim");
    view.items.clear();
    view.compile_display();
    check(!view.hit(80, 2) && !view.display.count, "Stale hit after unmount");

    // A translated pane can reveal the second mesh without rebuilding its items.
    view.modal = false;
    view.drawing = 0;
    view.panes.emplace_back().id = "doc";
    view.items.resize(2);
    for (auto& i : view.items) {
        i.kind = "image";
        i.style = "model";
        i.pane = "doc";
        i.w = i.h = 80;
        i.clip = Rect{0, 0, 200, 160};
    }
    view.items[1].y = 200;
    view.compile_display();
    check(view.model_count == 2, "Offscreen mesh missing from pass planning");
    view.items.pop_back();
    view.compile_display();
    check(view.model_count == 1, "Single viewport did not recover after removing a mesh");
    view.items.clear();
    view.compile_display();
    check(!view.model_count, "Unmounted mesh still prevents replay");
}

// Keep effects in memory. Tests must never open a URL or change the desktop clipboard.
static decltype(View::workspace_step) driver;
static Json effects;
static bool prepare(void *window, const Json *event, Json *out, std::vector<Item> *items,
                    std::vector<ScrollPane> *panes, Item *old, size_t count) {
    if (!driver(window, event, out, items, panes, old, count)) return false;
    effects = Json::object();
    for (auto key : {"copyText", "openUrl"}) {
        if (out->contains(key)) effects[key] = out->at(key);
        out->erase(key);
    }
    return true;
}

static Json snapshot(const View &view) {
    auto rect = [](Rect r) -> Json { return {r.x, r.y, r.w, r.h}; };
    Json rows = Json::array(), panes = Json::array();
    for (const auto &p : view.panes)
        panes.push_back({p.id, rect(p.rect), p.offset, p.maximum, p.step, p.parent, p.horizontal, p.modal});
    for (const auto &i : view.items) {
        const Rect box{i.x, i.y, i.w, i.h};
        // A retained window may have additional rows fully outside the clip.
        auto visible = i.clip ? box.intersect(*i.clip) : box;
        if (visible.w <= 0 || visible.h <= 0) continue;
        Json lines = Json::array();
        for (const auto &l : i.lines) lines.push_back({l.text, l.x, l.baseline, l.width});
        rows.push_back({i.id,           i.pane,         i.kind,        rect(box), i.clip ? rect(*i.clip) : Json(),
                        i.action,       i.enabled,      i.interaction, i.modal,   i.observe_hover,
                        i.host_keys,    i.value,        i.label,       i.font,    i.size,
                        i.fill,         i.stroke,       i.ink,         i.border,  i.radius,
                        i.fill_opacity, i.focus_stroke, lines,         i.style,   i.spacing,
                        i.end_fill,     i.fill_stop,    i.arc_start,   i.arc_end, i.shadow_sigma,
                        i.group,        i.focus_for,    i.tab_entry,   i.keys,    i.accessible_name,
                        i.latest_drag,  i.read_only,    i.maximum,     i.live,    i.placeholder});
        if (i.effect.mode) {
            const auto &e = i.effect;
            rows.back().push_back({e.mode, e.stop, e.angle, e.period, e.width, e.opacity, e.from, e.via, e.to});
        }
        if (i.style == "model")
            rows.back().push_back({i.image_turns, i.model_pitch, i.model_scale, i.model_film});
    }
    return {view.modal, view.focus, effects, panes, rows, view.window_keys, view.background};
}

static void replay(Frames &frames, bool full) {
    if (full) setenv("GOO_FULL_PROJECTION", "1", 1);
    else unsetenv("GOO_FULL_PROJECTION");
    View view;
    check(view.open_source(), "Open gallery");
    driver = std::exchange(view.workspace_step, prepare);
    size_t frame = 0;
    auto send = [&](Json event) {
        check(view.request(event), event.dump());
        auto actual = snapshot(view);
        if (full) frames.push_back(std::move(actual));
        else if (frames.at(frame) != actual) {
            auto first = Json::diff(frames.at(frame), actual).at(0);
            if (first["op"] == "replace")
                first["expected"] = frames.at(frame).at(Json::json_pointer(first["path"].get<string>()));
            throw std::runtime_error("Frame " + std::to_string(frame) + " " + event.dump() + " " + first.dump());
        }
        ++frame;
    };
    auto item = [&](const string &id) -> const Item & {
        for (auto &i : view.items)
            if (i.id == id) return i;
        throw std::runtime_error("Missing " + id);
    };
    auto viewport = [&](int w, int h) {
        view.width = w;
        view.height = h;
        send({{"type", "viewport"}, {"width", w}, {"height", h}});
    };
    auto click = [&](string id) {
        check(item(id).action, id);
        send({{"type", "activate"}, {"id", id}});
    };
    auto check_hit = [&](string id) {
        const auto &i = item(id);
        check(view.hit(i.x + i.w / 2, i.y + i.h / 2) == &i, "Missed hit on " + id);
    };
    auto key = [&](string id, string k) { send({{"type", "key"}, {"id", id}, {"key", k}}); };
    auto type = [&](string id) {
        for (string value : {"a", "ab", "abc", "ab", "abc"}) {
            send({{"type", "input"}, {"id", id}, {"value", value}});
            check(item(id).value == value, "Stale edit in " + id);
        }
    };
    auto scroller = [&](const string &id) -> const ScrollPane & {
        auto p = view.find_pane(id);
        check(p, "Missing scroll pane " + id);
        return *p;
    };
    auto scroll = [&](string id, int y) {
        send({{"type", "scroll"}, {"id", id}, {"offset", y}});
        check(scroller(id).offset == y, id);
    };
    auto visit = [&](string page) {
        click("catalog/back");
        send({{"type", "input"}, {"id", "catalog/search"}, {"value", page}});
        click("catalog/go/" + page);
    };
    auto tick = [&](int ms) { send({{"type", "tick"}, {"timeMs", ms}}); };

    viewport(1200, 840);
    const string chart = "chart/scroll";
    // Use the window driver here. A second device's release must not steal a touch.
    const auto area = scroller(chart).rect;
    SDL_Event pointer{};
    pointer.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    pointer.button.button = SDL_BUTTON_LEFT;
    pointer.button.which = SDL_TOUCH_MOUSEID;
    pointer.button.x = area.x + 2;
    pointer.button.y = area.y + area.h / 2;
    bool redraw = false;
    check(view.event(pointer, redraw) && view.phase, "Capture scroll pane");
    pointer.type = SDL_EVENT_MOUSE_BUTTON_UP;
    pointer.button.which = 7;
    check(view.event(pointer, redraw) && view.phase, "Foreign release stole capture");
    SDL_Event move{};
    move.type = SDL_EVENT_MOUSE_MOTION;
    move.motion.which = SDL_TOUCH_MOUSEID;
    move.motion.state = SDL_BUTTON_LMASK;
    move.motion.x = pointer.button.x;
    move.motion.y = pointer.button.y - 24;
    check(view.event(move, redraw) && scroller(chart).offset == 24, "Captured vertical pan");
    pointer.button.which = SDL_TOUCH_MOUSEID;
    check(view.event(pointer, redraw) && !view.phase && view.pressed.empty(), "Touch release");
    scroll(chart, 0);
    int end = scroller(chart).maximum;
    for (int y : {1, 415, 416, 417, 835, end - 1100, end - 400, end, end - 400, 416, 0}) scroll(chart, y);
    check_hit("chart/hit/AreaStacked/2");
    auto caption = [&] { return item("chart/AreaStacked/note").lines.at(0).text; };
    auto idle = caption();
    auto hover = [&](bool inside) {
        send({{"type", "hover"}, {"id", "chart/hit/AreaStacked/2"}, {"inside", inside}});
        check((caption() != idle) == inside, "Hover caption");
    };
    hover(true);
    hover(false);
    hover(true);
    scroll(chart, 2);
    check(caption() == idle, "Stale caption after scrolling");
    hover(true);
    key("chart/area", "Home");
    check(caption() == idle, "Stale caption after Home");
    hover(true);
    click("chart/replay");
    check(caption() == idle, "Stale caption after Replay");
    check(view.ticking, "Start animation");
    tick(1000);
    tick(1140);
    tick(1301);
    check(!view.ticking, "Chart animation did not settle");
    for (int width : {1000, 1001, 1002, 1001, 1002, 1003, 1004, 1005, 1011}) {
        viewport(width, 720);
        check_hit("chart/hit/AreaStacked/2");
    }
    for (int y = 416; y < scroller(chart).maximum; y += 832) {
        scroll(chart, y);
        viewport(1001, 720);
        viewport(1002, 720);
    }
    scroll(chart, 0);
    viewport(1200, 841);
    viewport(937, 1172);
    key("chart/area", "End");
    const auto bottom = scroller(chart).maximum;
    check(scroller(chart).offset == bottom, "Chart End");
    key("chart/area", "PageUp");
    check(scroller(chart).offset < bottom && scroller(chart).offset > 0, "Chart PageUp");
    key("chart/area", "Home");
    check(scroller(chart).offset == 0, "Chart Home");
    viewport(390, 844);
    for (int y : {415, 416, 835, 417, scroller(chart).maximum, 0}) scroll(chart, y);
    viewport(1200, 840);

    visit("base/text-view");
    const string text = "text-view/selection", pane = "text-view/scroll";
    auto drag = [&](string phase, int x, int y) {
        send({{"type", "drag"}, {"id", text}, {"phase", phase}, {"x", x}, {"y", y}});
    };
    scroll(pane, 1);
    scroll(pane, 26);
    viewport(937, 1173);
    viewport(700, 850);
    viewport(390, 844);
    viewport(1200, 840);
    scroll(pane, 0);
    // The same endpoint is a link click only if the pointer never selected other text.
    for (bool moved : {false, true}) {
        drag("begin", 161, 192);
        if (moved) drag("move", 240, 192);
        drag("end", 161, 192);
        check(effects.contains("openUrl") != moved, "Link gesture");
    }
    drag("begin", 35, 200);
    drag("move", 180, 245);
    int below = int(item(text).h) + 25;
    drag("move", 130, below);
    // Deliver a burst through the renderer. Only the newest sample should reach the next tick.
    for (int x : {50, 110, 340, 57}) check(view.drag_event(item(text), "move", x, below), "Edge drag");
    if (!full) check(view.edge_motion.has_value(), "Edge motion was not coalesced");
    for (int i = 0; i < 8; ++i) tick(2000 + i * 16);
    check(scroller(pane).offset > 0 && !view.edge_motion, "Edge scroll stalled");
    drag("move", 115, 170);
    drag("end", 120, 220);
    key(text, "Ctrl+C");
    check(!effects.at("copyText").get<string>().empty(), "Empty selection");
    drag("begin", 80, 180);
    drag("move", 90, -20);
    check(view.drag_event(item(text), "move", 300, -20), "Top edge drag");
    key(text, "Ctrl+C");
    check(!view.edge_motion && !effects.at("copyText").get<string>().empty(), "Copy must flush pending selection");
    auto before = scroller(pane).offset;
    tick(2300);
    check(scroller(pane).offset < before, "Copy interrupted edge scrolling");
    drag("cancel", 120, 75);
    check(!view.ticking && !item(text).active_drag_edge, "Cancellation left edge active");
    drag("begin", 60, 120);
    drag("move", 85, below);
    check(view.drag_event(item(text), "move", 220, below), "Queued motion before release");
    drag("end", 300, 130);
    check(!view.edge_motion && !item(text).active_drag_edge, "Release left edge active");
    before = scroller(pane).offset;
    tick(2320);
    check(scroller(pane).offset == before, "Scrolled after release");
    key(text, "Escape");
    key(text, "PageDown");
    key(text, "PageUp");
    // A drag beginning in a table cell stays in that cell even over another row.
    scroll(pane, 2400);
    drag("begin", 28, 120);
    drag("move", 300, 160);
    drag("end", 300, 160);
    key(text, "Ctrl+C");
    check(effects.at("copyText") == "Cell 0", "Table selection crossed cells");
    // Reusing a width across different documents must not leak the preceding hit table.
    for (string page : {"base/text-selection", "component/text-view"}) {
        visit(page);
        string target = page == "base/text-selection" ? "text-selection/selection" : "introduction/selection";
        key(target, "Ctrl+A");
        key(target, "Ctrl+C");
        check(effects.at("copyText").get<string>().size() > 6, "Wrong document selection");
    }

    visit("base/radio-group");
    const string radio = "base-form/radio-group/choice/";
    auto stops = [&](int selected) {
        for (int i = 0; i < 3; ++i)
            check(view.candidate(item(radio + std::to_string(i)), nullptr) == (i == selected), "Radio Tab stop");
    };
    stops(0);
    view.focus_on(&item(radio + "0"));
    SDL_Event arrow{};
    arrow.type = SDL_EVENT_KEY_DOWN;
    arrow.key.key = SDLK_DOWN;
    check(view.event(arrow, redraw) && view.focus == radio + "1", "Arrow did not focus the next peer");
    stops(1);
    arrow.key.mod = SDL_KMOD_SHIFT;
    check(view.event(arrow, redraw) && view.focus == radio + "1", "Modified arrow changed the selection");
    arrow.key.mod = SDL_KMOD_NONE;
    arrow.key.key = SDLK_UP;
    check(view.event(arrow, redraw) && view.focus == radio + "0", "Reverse traversal did not restore selection");
    stops(0);
    click(radio + "1");
    stops(1);
    check(view.focus == radio + "1", "Radio focus did not follow selection");
    click(radio + "0");
    stops(0);
    visit("component/collapsible");
    auto sibling = [&] { return item("component/collapsible/faq").y; };
    const auto y = sibling();
    click("component/collapsible/order");
    check(sibling() > y, "Sibling did not move below expanded parent");
    click("component/collapsible/order");
    check(sibling() == y, "Sibling did not return");
    visit("component/popover");
    auto panel = [&] { return item("component/popover/panel").x; };
    const auto x = panel();
    viewport(600, 780);
    check(panel() != x, "Anchored popover did not reposition");
    key("component/popover/dismiss", "Escape");
    check(!view.modal, "Popover dismissal");
    viewport(1200, 840);
    visit("component/dialog");
    send({{"type", "motionPreference"}, {"reduced", true}});
    click("component/dialog/open/basic");
    check(view.modal, "Open dialog");
    send({{"type", "input"}, {"id", "component/dialog/name"}, {"value", "Ada"}});
    click("component/dialog/date");
    key("component/dialog/cal/focus", "Right");
    key("component/dialog/cal/focus", "Return");
    click("component/dialog/other");
    send({{"type", "input"}, {"id", "component/dialog/name"}, {"value", "out of scope"}});
    click("component/dialog/close");
    check(item("component/dialog/name").value == "Ada", "Nested modal leaked input");
    click("component/dialog/confirm");
    check(!view.modal, "Close dialog");
    const auto &opener = item("component/dialog/open/basic");
    pointer.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    pointer.button.which = 1;
    pointer.button.x = opener.x + opener.w / 2;
    pointer.button.y = opener.y + opener.h / 2;
    check(view.event(pointer, redraw) && view.phase, "Press dialog opener");
    SDL_Event blur{};
    blur.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    check(view.event(blur, redraw) && !view.phase, "Release on blur");
    pointer.type = SDL_EVENT_MOUSE_BUTTON_UP;
    check(view.event(pointer, redraw) && !view.modal, "Stale release reopened dialog");

    // Locate the growing field in a full column, then test edits while the column is scrolled.
    visit("component/input-group");
    const string custom = "component-input-group/custom", next = "component-input-group/profile-name";
    const string search = "component-input-group/search", trailing = search + "/right0";
    // Two nested padding regions consume the entire available width.
    for (int width : {67, 75, 90, 91}) {
        viewport(width, 8192);
        check(item(next + "/frame").w == std::max(0, width - 90), "Padded frame saturation");
    }
    viewport(390, 8192);
    const auto edit = item(search).w, edge = item(trailing).x, left = item(search).x;
    for (int width : {391, 389, 390}) {
        viewport(width, 8192);
        check(item(search).x == left && item(search).w == edit + (width - 390) &&
              item(trailing).x == edge + (width - 390), "Editable viewport and trailing label");
        check_hit(search);
    }
    send({{"type", "input"}, {"id", custom}, {"value", string(100, 'W')}});
    const auto narrow = item(custom).h;
    viewport(450, 8192);
    check(item(custom).h < narrow, "Soft wrapping responds to the new editing width");
    viewport(390, 8192);
    check(item(custom).h == narrow, "Reversing a resize restores the soft breaks");
    send({{"type", "input"}, {"id", custom}, {"value", ""}});
    viewport(1200, 8192);
    const int top = int(item(custom).y) - 200;
    viewport(1200, 840);
    scroll("catalog/body", top);
    const auto h = item(custom).h, first = item(next).y, parent = item(custom + "/frame").h;
    for (string value : {"One\nTwo\nThree", ""}) {
        send({{"type", "input"}, {"id", custom}, {"value", value}});
        const auto growth = item(custom).h - h;
        check(value.empty() ? growth == 0 : growth > 0, "Textarea auto-height");
        check(item(custom + "/frame").h == parent + growth && item(next).y == first + growth, "Column reflow");
    }
    visit("component/message-history");
    viewport(1200, 900);
    const string history = "history/list";
    const string anchored = "history/row/500001";
    auto position = [&] { return item(anchored).y - scroller(history).rect.y; };
    const auto original = position();
    int middle = scroller(history).offset;
    check(middle > (1 << 24), "History did not reach large pixel coordinates");
    scroll(history, middle + 1);
    check(position() == original - 1, "Lost a pixel at a large offset");
    click("history/reflow");
    check(position() == original - 1 && scroller(history).offset > middle, "Reflow moved the anchor");
    int reflowed = scroller(history).offset;
    click("history/prepend");
    check(position() == original - 1 && scroller(history).offset > reflowed, "Prepend moved the anchor");
    viewport(390, 840);
    click("history/reflow");
    check(position() == original - 1, "Mobile reflow moved the anchor");
    click("history/latest");
    check(scroller(history).offset == scroller(history).maximum, "Missing tail");
    click("history/first");
    check(!scroller(history).offset && item("history/row/1000025").h > 0, "Missing prepended message");
    click("history/middle");
    visit("journal");
    viewport(1200, 900);
    const string paper = "journal/list";
    const string figure = "journal/model";
    const string turn = "journal/turn";
    const string paragraph = "journal/p/10";
    const auto figureTop = item(turn).y;
    const auto angle = item(figure).image_turns;
    auto select = [&](string phase, int x) {
        send({{"type", "drag"}, {"id", paragraph}, {"phase", phase}, {"x", x}, {"y", 18}});
    };
    auto highlighted = [&] {
        return std::any_of(view.items.begin(), view.items.end(), [&](const Item &i) {
            return i.id.starts_with(paragraph + "/") && i.id.ends_with("/highlight");
        });
    };
    check_hit(paragraph);
    select("begin", 24);
    select("move", 180);
    select("end", 180);
    check(highlighted(), "Missing inline selection");
    scroll(paper, 1);
    check(item(turn).y == figureTop - 1, "Lost one pixel in drawing translation");
    check_hit(turn);
    const int inside = int(figureTop - scroller(paper).rect.y) + 16;
    scroll(paper, inside);
    check_hit("journal/finish");
    check(view.hit(item(turn).x + 100, scroller(paper).rect.y - 1) != &item(turn), "Hit beyond drawing clip");
    key(turn, "Right");
    check(item(figure).image_turns != angle, "Keyboard orbit");
    const auto rotated = item(figure).image_turns;
    const auto tint = item(figure).ink;
    click("journal/finish");
    check(item(figure).ink != tint && item(figure).image_turns == rotated, "Material changed the camera");
    auto relative = [&] { return item(turn).y - scroller(paper).rect.y; };
    auto figureOffset = relative();
    click("journal/note");
    check(relative() == figureOffset && scroller(paper).offset > inside, "Inserting a note moved the camera");
    viewport(390, 700);
    check(relative() == figureOffset, "Narrow column lost figure anchor");
    check(!view.find_pane("catalog/body"), "Drawing overscan scrolled the outer workspace");
    scroll(paper, scroller(paper).maximum);
    check(!view.find_pane("catalog/body"), "The last paragraph changed outer scroll bounds");
    scroll(paper, 0);
    check(highlighted(), "Remount lost the selected range");
    viewport(1200, 900);
    check(highlighted() && item(figure).image_turns == rotated, "Selection or camera lost on reflow");
    visit("component/message-scroller");
    for (int w : {390, 391, 390, 440, 1001, 1002}) viewport(w, 840);
    const string thread = "thread/main/scroll";
    scroll(thread, 0);
    viewport(391, 840);
    scroll(thread, scroller(thread).maximum);
    click("thread/main/append");
    viewport(390, 840);
    visit("component/calendar");
    viewport(600, 1100);
    key("cal/single/focus", "Right");
    key("cal/single/focus", "Return");
    viewport(600, 1101);
    viewport(600, 1100);
    check(scroller("cal/strip").horizontal, "Calendar strip");
    auto limit = scroller("cal/strip").maximum;
    auto crop = [&](string name) { return item("cal/multi/" + name + "/icon").clip.value(); };
    const auto prev = crop("prev");
    scroll("cal/strip", 7);
    check(crop("prev").x == prev.x - 7, "Calendar icon crop did not move");
    check_hit("cal/multi/prev");
    scroll("cal/strip", limit);
    check(crop("next").w == prev.w, "Missing right icon crop");
    check_hit("cal/multi/next");
    click("cal/multi/next");
    scroll("cal/strip", 0);
    visit("component/date-picker");
    click("dp/default/field");
    key("dp/default/cal/focus", "Right");
    viewport(601, 1100);
    key("dp/default/cal/focus", "Escape");
    visit("component/form");
    click("component-form/date");
    key("component-form/calendar/focus", "Left");
    key("component-form/calendar/focus", "Return");
    visit("component/input");
    type("component-field/input/default");
    viewport(1200, 2650);
    auto insert = [&](const char *text) {
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = text;
        check(view.event(event, redraw), "SDL text input");
    };
    auto expect_edit = [&](const string &id, const string &text, size_t at) {
        check(item(id).value == text && view.caret == at && view.anchor == at,
              id + " got " + item(id).value + " at " + std::to_string(view.caret));
    };
    const string phone = "component-field/input/phone", money = "component-field/input/currency";
    const string plain = "component-field/input/default";
    view.focus_on(&item(plain));
    view.anchor = 2;
    view.caret = 1;
    SDL_Event composing{};
    composing.type = SDL_EVENT_TEXT_EDITING;
    composing.edit.text = "中🙂文";
    composing.edit.start = composing.edit.length = 1;
    check(view.event(composing, redraw) && item(plain).value == "abc" && view.caret == 1 && view.anchor == 2,
          "Preedit changed the committed selection");
    check(view.paint_selection().caret == 4 && view.paint_selection().anchor == 8, "IME character offsets must map to UTF-8");
    insert("字");
    expect_edit(plain, "a字c", 4);
    check(view.preedit.empty(), "Commit left stale preedit");
    composing.edit.start = -1;
    check(view.event(composing, redraw) && view.paint_selection().caret == 14, "Unset IME caret goes at the end");
    view.focus_on(&item(phone));
    check(view.preedit.empty() && item(plain).value == "a字c", "Preedit survived a change of field");
    insert("1234567890");
    expect_edit(phone, "(123)-456-7890", 14);
    view.anchor = 6;
    view.caret = 9;
    insert("987");
    expect_edit(phone, "(123)-987-7890", 9);
    insert("z");
    expect_edit(phone, "(123)-987-7890", 9);
    view.focus_on(&item(money));
    insert("−１２３４５。６７８９");
    expect_edit(money, "-12,345.678", 11);
    view.caret = view.anchor = 2;
    insert("0");
    expect_edit(money, "-102,345.678", 3);
    visit("component/otp-input");
    const string otp = "component-otp/default";
    view.focus_on(&item(otp));
    insert("a０12");
    insert("3 4567");
    expect_edit(otp, "012345", 6);
    arrow.key.key = SDLK_LEFT;
    check(view.event(arrow, redraw), "OTP left");
    expect_edit(otp, "012345", 6);
    arrow.key.key = SDLK_BACKSPACE;
    check(view.event(arrow, redraw), "OTP backspace");
    expect_edit(otp, "01234", 5);
    const string shorter = "component-otp/custom";
    view.focus_on(&item(shorter));
    insert("7");
    expect_edit(shorter, "654321", 6);
    check(view.event(arrow, redraw), "OTP overlong backspace");
    expect_edit(shorter, "65432", 5);
    viewport(1200, 840);
    visit("effects");
    check_hit("fx/play");
    check_hit("fx/word");
    check(item("fx/play").effect.program == 1 && item("fx/word").effect.program == 1 &&
        !item("fx/play").effect.ink() && item("fx/word").effect.ink(), "Shared published paint on fill and ink");
    click("fx/mode/2");
    click("fx/play");
    check(item("fx/stage").effect.mode == 3 && item("fx/word").effect.mode == 8 &&
        item("fx/play").effect.period > 0 && item("fx/word").effect.program == 0 &&
        item("fx/ring").effect.width > 0, "Shared animated conic ramp and independent outline");
    viewport(390, 844);
    send({{"type", "input"}, {"id", "fx/blur"}, {"value", "0"}});
    check(item("fx/glass").effect.width == 0 && item("fx/word").read_only, "Glass and selectable ink");
    click("fx/reset");
    viewport(1200, 840);
    visit("component/button");
    click("component/button/options");
    click("component/button/options/Selected");
    visit("component/button-group");
    click("component/button-group/size");
    click("component/button-group/size/Large");
    visit("component/tabs");
    viewport(1200, 2200);
    click("component/tabs/add");
    click("component/tabs/tab/Dynamic Tabs/2");
    click("component/tabs/remove");
    visit("component/editor-diff");
    send({{"type", "editor-selection"}, {"id", "component-editor/Original"}, {"anchor", 1}, {"caret", 7}});
    viewport(602, 1101);
    send({{"type", "editor-fold"}, {"id", "component-editor/Modified"}, {"row", 3}});
    // Move the two palette panes independently, then exercise the shared
    // preferences token without changing the application theme.
    viewport(937, 1172);
    visit("component/theme");
    for (string id : {"component/theme/nav", "component/theme/colors"}) {
        for (int n : {1, scroller(id).maximum, 0}) scroll(id, n);
    }
    visit("component/settings");
    const string settings = "component/settings/scroll";
    for (int n : {1, scroller(settings).maximum, 0}) scroll(settings, n);
    viewport(1200, 840);

    visit("component/data-table");
    // The toolbar keeps the same visible ID while its binding acquires new dimensions.
    const auto& trigger = item("component/data-table/size");
    pointer.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    pointer.button.which = 7;
    pointer.button.x = trigger.x + trigger.w / 2;
    pointer.button.y = trigger.y + trigger.h / 2;
    check(view.event(pointer, redraw) && view.pressed == "component/data-table/size", "Toolbar capture");
    viewport(1200, 840);
    check(view.phase && !view.pressed.empty(), "Stable projection cancelled capture");
    viewport(1001, 840);
    check(!view.phase && view.pressed.empty(), "Rebound toolbar kept capture");
    pointer.type = SDL_EVENT_MOUSE_BUTTON_UP;
    check(view.event(pointer, redraw), "Release of replaced control");
    for (int w : {1002, 1001, 1200}) viewport(w, 840);
    const string cell = "component/data-table/cell/0/symbol";
    // Cross a column boundary with both edge rows clipped, then reverse.
    scroll("component/data-table/yscroll", 1);
    for (int x : {1, 48, 99, 100, 101, 99, 0}) scroll("component/data-table/xscroll", x);
    for (int y : {31, 32, 33, 0}) scroll("component/data-table/yscroll", y);
    for (bool inside : {true, false})
        send({{"type", "hover"}, {"id", cell}, {"inside", inside}});
    click(cell);
    auto pinnedX = item(cell).x;
    scroll("component/data-table/yscroll", 55);
    // Resize across a toolbar wrap. Retained cells need the new viewport
    // dimensions for the following scroll and context-menu bindings.
    viewport(937, 1172);
    viewport(940, 1170);
    scroll("component/data-table/xscroll", 70);
    scroll("component/data-table/yscroll", 0);
    const string moving = "component/data-table/cell/0/change_percent";
    auto cellX = item(moving).x;
    scroll("component/data-table/xscroll", 84);
    check(item(cell).x == pinnedX && item(moving).x == cellX - 14, "Frozen and scrolling lanes");
    check_hit(moving);
    send({{"type", "contextMenu"}, {"id", moving}, {"x", 9}, {"y", 7}});
    check(item("component/data-table/popup").x == cellX - 14 + 9, "Menu lost its moved anchor");
    send({{"type", "dismiss"}, {"id", "component/data-table/dismiss"}});
    viewport(1200, 840);
    scroll("component/data-table/xscroll", scroller("component/data-table/xscroll").maximum);
    scroll("component/data-table/xscroll", 0);
    check_hit(cell);
    visit("component/message-scroller");
    scroll("thread/main/scroll", 50);
    click("thread/main/prepend");
    check(scroller("thread/main/scroll").offset > 50, "Prepending lost the reader anchor");
    send({{"type", "input"}, {"id", "thread/main/input"}, {"value", "Draft"}});
    check(item("thread/main/input").value == "Draft", "Message draft");
    click("thread/main/send");
    // These controls only mount when their overlays open. Validate the native paint contract then.
    visit("component/color-picker");
    click("component-color/theme");
    check(item("component-color/hex").focus_stroke == -1, "Hex field focus stroke");
    send({{"type", "input"}, {"id", "component-color/hex"}, {"value", "#6655ee"}});
    key("component-color/hex", "Return");
    visit("component/root");
    click("component/root/layer/dialog");
    check(item("component/root/cancel").fill_opacity == .2f, "Root scrim opacity");
    click("component/root/cancel");
    // Compare clipped, translated glyph baselines and hit bounds with flat paint.
    visit("component/scrollable");
    const string axis = "component/scrollbar/scroll/";
    for (int y : {1, 49, 50, 51, 0}) scroll(axis + "y", y);
    scroll(axis + "x", 712);
    scroll(axis + "y", scroller(axis + "y").maximum);
    viewport(500, 610);
    scroll(axis + "x", 0);
    viewport(1200, 840);
    visit("base/dialog");
    click("base/dialog/trigger");
    type("base/dialog/name");
    click("base/dialog/save");
    check(!view.modal, "Base dialog stayed mounted");
    visit("base/motion");
    click("motion/demo/Keyframes");
    tick(1000);
    tick(1110);
    visit("live-region");
    click("live/save");
    click("live/fail");
    viewport(310, 680);
    viewport(1200, 840);
    visit("component/textarea");
    type("textarea/main");
    const string draft = "one, two: ~\n例";
    send({{"type", "input"}, {"id", "textarea/main"}, {"value", draft}});
    click("catalog/inspect");
    click("catalog/paint/cancel");
    check(item("textarea/main").value == draft, "Inspector round trip lost draft");
    click("catalog/inspect");
    click("catalog/paint/scope");
    check(item("textarea/main").value == draft, "Theme isolation lost draft");
    click("catalog/inspect");
    click("catalog/paint/reset");
    visit("files");
    const string indicator = "component-choice/checkbox/all-files/indicator";
    const auto originalFill = item(indicator).fill;
    const string allFiles = "component-choice/checkbox/all-files";
    const auto stateBefore = item(allFiles).value;
    click("catalog/inspect");
    click("pick/source/" + indicator);
    click("catalog/slot/sys/lede");
    send({{"type", "input"}, {"id", "catalog/paint/lede"}, {"value", "Everything"}});
    click("catalog/paint/apply");
    check(item(allFiles).label == "Everything" && item(allFiles).value == stateBefore, "Role edit reset checkbox");
    click("catalog/inspect");
    click("catalog/paint/unset");
    check(item(allFiles).label == "All files", "Did not restore inherited label");
    click("catalog/inspect");
    click("pick/source/" + indicator);
    click("catalog/slot/gov/goo/controls/fill");
    click("catalog/paint/color/#5856d6");
    click("catalog/paint/apply");
    check(item(indicator).fill != originalFill, "No live paint override");
    click("catalog/inspect");
    click("catalog/paint/radius");
    send({{"type", "input"}, {"id", "catalog/paint/hex"}, {"value", "0"}});
    click("catalog/paint/apply");
    check(item(indicator).fill != originalFill && item(indicator).radius == 0, "Lost stacked override");
    click("catalog/inspect");
    click("catalog/paint/unset");
    check(item(indicator).fill != originalFill && item(indicator).radius == 4, "Revert changed another property");
    click("catalog/inspect");
    click("catalog/paint/reset");
    check(item(indicator).fill == originalFill, "Reset left a stale override");
    visit("component/questionnaire");
    viewport(1200, 1820);
    click("questions/validation/next");
    type("questions/validation/input");
    click("questions/validation/next");
    viewport(1200, 840);
    scroll("catalog/body", scroller("catalog/body").maximum);
    click("questions/open-dialog");
    check(item("questions/dismiss").fill_opacity == 68.f / 255, "Questionnaire scrim opacity");
    click("questions/cancel");
    visit("component/textarea");
    check(item("textarea/main").value == draft, "Navigating lost draft");
    visit("component/chart");
    scroll(chart, 630);
    visit("component/plot");
    check(scroller(chart).offset == 630, "Shared plot scroll position");
    // Exercise both edges of a stretched label with a local atlas clip,
    // then reverse the resize. The reference emits absolute paint.
    visit("component/theme");
    send({{"type", "combo"}, {"id", "component/theme/theme"}, {"action", "open"}});
    click("component/theme/choice/11");
    click("component/theme/apply");
    visit("component/layout-direction");
    click("direction/toggle");
    for (string page : {"component/plot", "component/input", "component/textarea", "component/data-table"}) {
        visit(page);
        for (int width : {1001, 1002, 1001, 390, 391}) viewport(width, 720);
        if (page == "component/textarea")
            check(item("textarea/main").value == draft, "Appearance change lost the draft");
    }
    viewport(1001, 720);
    scroll("component/data-table/xscroll", 1);
    if (!full) check(frame == frames.size(), "Missing replay frames");
}

// Time the input consumer, keeping event construction and assertions outside the interval.
static double timed_request(View &view, const Json &event) {
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    check(view.request(event), "Request failed");
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// The Foil benchmark supplies the event stream, including warmup.
static void sweep(const char *page) {
    View view;
    check(view.open_source(page), page);
    Json track;
    std::cin >> track;
    const string pane = track.value("pane", "");
    std::vector<double> samples;
    for (auto &event : track.at("events")) {
        view.width = event.at("width");
        view.height = event.at("height");
        event["type"] = "viewport";
        samples.push_back(timed_request(view, event));
        check(!view.items.empty(), page);
        if (!pane.empty()) check(view.find_pane(pane), "Missing benchmark pane");
    }
    std::cout << Json(samples) << '\n';
}

static void measure(View &view, string label, int count, auto event, auto verify) {
    std::vector<double> samples;
    for (int i = 1; i <= count; ++i) {
        auto e = event(i);
        samples.push_back(timed_request(view, e));
        verify(e, samples.back());
    }
    std::sort(samples.begin(), samples.end());
    std::cout << label << " (" << count << " events) CPU ms p95 " << samples[(95 * count - 1) / 100]
              << " max " << samples.back() << " over budget "
              << (samples.end() - std::upper_bound(samples.begin(), samples.end(), 1000.0 / 240)) << '\n';
}

// Only the live pane knows its scroll limits and initial document position.
static void scroll(const string &name, const Json &plan) {
    View view;
    const string page = plan.at("page");
    check(view.open_source(page.c_str()), page);
    view.width = plan.at("width");
    view.height = plan.at("height");
    check(view.request({{"type","viewport"}, {"width",view.width}, {"height",view.height}}), "Viewport");
    const auto epoch = view.drawing_epoch;
    const bool table = name == "columns" || name == "table";
    for (const auto &track : plan.at("tracks")) {
        const string id = track.at("id"), motion = track.at("motion");
        const auto &travel = track.at("travel");
        const auto *pane = view.find_pane(id);
        check(pane && pane->maximum > 0 && !travel.empty(), "Missing track " + id);
        const int limit = pane->maximum, start = pane->offset;
        if (name == "history") check(start > (1 << 24), "Missing large offset");
        if (name == "journal") {
            check(view.drawing >= 0 && &view.panes.at(view.drawing) == pane, "Missing drawing root");
            std::cout << "Document travel " << limit << " px\n";
        }
        auto event = [&](int i) {
            int distance = i ? travel.at(i - 1).get<int>() : 0;
            int offset;
            if (motion == "bounce") {
                int cycle = distance % (2 * limit);
                offset = std::min(cycle, 2 * limit - cycle);
            } else if (motion == "wrap") offset = distance % (limit + 1);
            else if (motion == "continue") offset = start + distance;
            else throw std::runtime_error("Unknown travel mode " + motion);
            return Json{{"type","scroll"}, {"id",id}, {"offset",offset}};
        };
        if (table) check(view.request(event(0)), "Start " + id);
        auto visible = [&] {
            std::set<string> ids;
            for (const auto &item : view.items)
                if (item.id.starts_with("component/data-table/cell/0/") && item.action) ids.insert(item.id);
            check(!ids.empty(), "Missing first row");
            return ids;
        };
        std::set<string> previous;
        if (table) previous = visible();
        int arrivals = 0, missed = 0;
        measure(view, id + " " + track.at("pixels").dump() + "px", travel.size(), event, [&](const Json &e, double ms) {
            auto current = view.find_pane(id);
            check(current && current->offset == e.at("offset"), "Stale " + id);
            if (name == "journal") check(view.drawing_epoch == epoch, "Pure scroll invalidated the drawing");
            if (name != "columns") return;
            auto next = visible();
            if (!std::includes(previous.begin(), previous.end(), next.begin(), next.end())) {
                ++arrivals;
                if (ms > 1000.0 / 240) ++missed;
            }
            previous = std::move(next);
        });
        if (name == "columns") std::cout << "Column arrivals " << arrivals << ", over budget " << missed << '\n';
        if (table) check(view.request(event(0)), "Reset " + id);
    }
    if (name == "journal") {
        check(view.request({{"type","activate"}, {"id","journal/finish"}}), "Change finish");
        check(view.drawing_epoch != epoch, "Material edit reused a stale drawing");
    }
}

// Keep a full undo stack while editing the next story in the same session.
static void typing(const Json &plan) {
    View view;
    const string page = plan.front().at("page");
    check(view.open_source(page.c_str()), page);
    driver = std::exchange(view.workspace_step, prepare);
    view.width = 1200;
    view.height = 840;
    auto send = [&](Json e) { check(view.request(e), "Request failed"); };
    auto visit = [&](string page) {
        send({{"type", "activate"}, {"id", "catalog/back"}});
        send({{"type", "input"}, {"id", "catalog/search"}, {"value", page}});
        send({{"type", "activate"}, {"id", "catalog/go/" + page}});
    };
    auto verify = [&](const string &id, const string &value) {
        for (const auto &item : view.items)
            if (item.id == id && item.value == value) return;
        throw std::runtime_error("Lost edit in " + id);
    };
    send({{"type", "viewport"}, {"width", view.width}, {"height", view.height}});
    for (size_t i = 0; i < plan.size(); ++i) {
        const auto &track = plan.at(i);
        if (i) visit(track.at("page"));
        const string id = track.at("id");
        const auto &values = track.at("values");
        check(values.size() >= 2, "Missing typing workload");
        measure(view, id, values.size(),
                [&](int i) { return Json{{"type", "input"}, {"id", id}, {"value", values.at(i - 1)}}; },
                [&](const Json &e, double) { verify(id, e.at("value")); });
    }
    visit(plan.front().at("page"));
    const string id = plan.front().at("id");
    const auto &values = plan.front().at("values");
    verify(id, values.back());
    send({{"type", "key"}, {"id", id}, {"key", "Ctrl+Z"}});
    verify(id, values.at(values.size() - 2));
}

// Same pin, same control ID, independent roots, retention and undo histories.
static void independent_windows() {
    auto open = [](View &v, int width) {
        check(v.open_source("component/textarea"), "Open independent editor");
        v.width = width;
        v.height = 820;
        check(v.request({{"type", "viewport"}, {"width", width}, {"height", v.height}}), "Editor viewport");
    };
    auto edit = [](View &v, string value) {
        check(v.request({{"type", "input"}, {"id", "textarea/main"}, {"value", value}}), "Edit");
    };
    auto undo = [](View &v, string expected) {
        check(v.request({{"type", "key"}, {"id", "textarea/main"}, {"key", "Ctrl+Z"}}), "Undo");
        for (const Item &i : v.items)
            if (i.id == "textarea/main" && i.value == expected) return;
        throw std::runtime_error("Cross-window undo or lost draft");
    };
    View first;
    open(first, 1200);
    edit(first, "first");
    {
        View second;
        open(second, 950);
        edit(second, "second");
        for (int i = 1; i <= 96; ++i) {
            edit(first, "first" + string(i, 'a'));
            edit(second, "second" + string(i, 'b'));
        }
        undo(second, "second" + string(95, 'b'));
    }
    undo(first, "first" + string(95, 'a'));
    View reopened;
    open(reopened, 980);
    edit(reopened, "fresh");
    edit(first, "survived");
    edit(reopened, "fresh!");
    undo(reopened, "fresh");
    undo(first, "first" + string(95, 'a'));
}

int main(int argc, char **argv) try {
    string dir = argc > 1 ? argv[1] : ".check/goo-host";
    setenv("GOO_WINDOW_DRIVER", (dir + "/workspace.so").c_str(), 1);
    setenv("GOO_WORKSPACE_PIN", (dir + "/gallery.p6").c_str(), 1);
    setenv("GOO_STORY", "catalog", 1);
    setenv("GOO_PAGE", "component/chart", 1);
    setenv("PL_HEAP_HUGE", "0", 0);
    unsetenv("PETAFAB_LIVE");
    unsetenv("GOO_COMPARE");
    unsetenv("GOO_GALLERY_TRACE");
    if (argc > 2) unsetenv("GOO_PAGE");
    if (argc == 4 && string(argv[2]) == "--sweep") {
        sweep(argv[3]);
        return 0;
    }
    if (argc > 2) {
        check(argc == 4 && string(argv[2]).starts_with("--"), "Pass --MODE and a Foil benchmark plan");
        std::ifstream file(argv[3]);
        Json plan;
        file >> plan;
        string name = string(argv[2]).substr(2);
        if (name == "typing") typing(plan.at("typing"));
        else scroll(name, plan.at("scroll").at(name));
        return 0;
    }
    display_index();
    independent_windows();
    Frames frames;
    replay(frames, true);
    replay(frames, false);
    std::cout << frames.size() << " native frames matched full Foil preparation\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
