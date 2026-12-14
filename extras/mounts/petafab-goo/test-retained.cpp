// Exercise the real window driver and input consumer without opening an SDL window.
#include "scene.hpp"
#include <chrono>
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
    click("component/dialog/other");
    send({{"type", "input"}, {"id", "component/dialog/name"}, {"value", "out of scope"}});
    click("component/dialog/close");
    check(item("component/dialog/name").value == "Ada", "Nested modal leaked input");
    click("component/dialog/confirm");
    check(!view.modal, "Close dialog");

    // Locate the growing field in a full column, then test edits while the column is scrolled.
    visit("component/input-group");
    viewport(1200, 8192);
    const string custom = "component-input-group/custom", next = "component-input-group/profile-name";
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
    visit("component/calendar");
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
    visit("component/textarea");
    type("textarea/main");
    const string draft = "one, two: ~\n例";
    send({{"type", "input"}, {"id", "textarea/main"}, {"value", draft}});
    click("catalog/inspect");
    click("catalog/paint/cancel");
    check(item("textarea/main").value == draft, "Inspector round trip lost draft");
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
    if (!full) check(frame == frames.size(), "Missing replay frames");
}

// Time the input consumer, keeping event construction and assertions outside the interval.
static void measure(View &view, string label, int count, auto event, auto verify) {
    using Clock = std::chrono::steady_clock;
    std::vector<double> samples;
    for (int i = 1; i <= count; ++i) {
        auto e = event(i);
        auto start = Clock::now();
        check(view.request(e), "Request failed");
        samples.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        verify(e, samples.back());
    }
    std::sort(samples.begin(), samples.end());
    std::cout << label << " (" << count << " events) CPU ms p95 " << samples[(95 * count - 1) / 100]
              << " max " << samples.back() << " over budget "
              << (samples.end() - std::upper_bound(samples.begin(), samples.end(), 1000.0 / 240)) << '\n';
}

static void table(bool columns) {
    setenv("GOO_PAGE", "component/data-table", 1);
    View view;
    check(view.open_source(), "Open gallery");
    view.width = 937;
    view.height = 1172;
    check(view.request({{"type", "viewport"}, {"width", view.width}, {"height", view.height}}), "Viewport");
    auto run = [&](string axis, int step) {
        string id = "component/data-table/" + axis + "scroll";
        auto pane = view.find_pane(id);
        check(pane && pane->maximum > 0, "Missing " + id);
        int limit = pane->maximum;
        auto event = [&](int i) {
            int offset = i * step % (columns ? 2 * limit : limit + 1);
            if (offset > limit) offset = 2 * limit - offset;
            return Json{{"type", "scroll"}, {"id", id}, {"offset", offset}};
        };
        check(view.request(event(0)), "Start " + id);
        auto visible = [&] {
            std::set<string> ids;
            for (const auto &item : view.items)
                if (item.id.starts_with("component/data-table/cell/0/") && item.action) ids.insert(item.id);
            check(!ids.empty(), "Missing first row");
            return ids;
        };
        auto previous = visible();
        int arrivals = 0, missed = 0;
        measure(view, axis + " " + std::to_string(step) + "px", columns ? 2048 : 64, event, [&](const Json &e, double ms) {
            auto current = view.find_pane(id);
            check(current && current->offset == e.at("offset"), "Stale " + id);
            if (!columns) return;
            auto next = visible();
            if (!std::includes(previous.begin(), previous.end(), next.begin(), next.end())) {
                ++arrivals;
                if (ms > 1000.0 / 240) ++missed;
            }
            previous = std::move(next);
        });
        if (columns) std::cout << "Column arrivals " << arrivals << ", over budget " << missed << '\n';
        check(view.request(event(0)), "Reset " + id);
    };
    run("x", 1);
    run("x", 48);
    if (columns) return;
    run("y", 1);
    run("y", 32);
}

// Keep a full undo stack while editing the next story in the same session.
static void typing() {
    setenv("GOO_PAGE", "component/textarea", 1);
    View view;
    check(view.open_source(), "Open gallery");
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
    auto run = [&](string id, int count) {
        measure(view, id, count,
                [&](int i) { return Json{{"type", "input"}, {"id", id}, {"value", string(i, 'r')}}; },
                [&](const Json &e, double) { verify(id, e.at("value")); });
    };
    send({{"type", "viewport"}, {"width", view.width}, {"height", view.height}});
    run("textarea/main", 100);
    visit("component/message-scroller");
    run("thread/main/input", 64);
    visit("component/textarea");
    verify("textarea/main", string(100, 'r'));
    send({{"type", "key"}, {"id", "textarea/main"}, {"key", "Ctrl+Z"}});
    verify("textarea/main", string(99, 'r'));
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
    if (argc == 3 && (string(argv[2]) == "--table" || string(argv[2]) == "--columns")) {
        table(string(argv[2]) == "--columns");
        return 0;
    }
    if (argc == 3 && string(argv[2]) == "--typing") {
        typing();
        return 0;
    }
    independent_windows();
    Frames frames;
    replay(frames, true);
    replay(frames, false);
    std::cout << frames.size() << " native frames matched full Foil preparation\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
