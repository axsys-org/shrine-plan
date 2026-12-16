// Measure the renderer-thread semantic projection on an actual prepared scene.
// Run with the native bridge object, on the same private AT-SPI bus as the replay.
#include "scene.hpp"
#include <atk/atk.h>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
using namespace goo_scene;
using Clock=std::chrono::steady_clock;

[[gnu::noinline]] static void sample(View& view)
{
    view.sync_accessibility();
    std::atomic_signal_fence(std::memory_order_seq_cst);
}

static Json timings(View& view,Item& target,bool change)
{
    std::vector<double> ns;
    constexpr int batch=16;
    const auto before=view.live_version;
    for (int i=0;i<512;i++) {
        const auto start=Clock::now();
        for (int j=0;j<batch;j++) {
            if (change) target.value=(j%2 ? "false":"true");
            sample(view);
        }
        ns.push_back(std::chrono::duration<double,std::nano>(Clock::now()-start).count()/batch);
    }
    std::sort(ns.begin(),ns.end());
    return {{"medianNs",ns[ns.size()/2]},{"p95Ns",ns[ns.size()*95/100]},
            {"publications",view.live_version-before},{"calls",ns.size()*batch}};
}
// Run ATK calls on the ATK thread after its outstanding publications.
static void inspect(void (*check)(AtkObject*)) {
    struct Probe { void (*check)(AtkObject*); GAsyncQueue *done; } p{check,g_async_queue_new()};
    g_idle_add([](gpointer data) -> gboolean {
        auto *p=static_cast<Probe*>(data);
        AtkObject *window=atk_object_ref_accessible_child(atk_get_root(),0);
        g_assert_nonnull(window);
        p->check(window);
        g_object_unref(window);
        g_async_queue_push(p->done,p);
        return G_SOURCE_REMOVE;
    },&p);
    g_assert_true(g_async_queue_timeout_pop(p.done,5000000)==&p);
    g_async_queue_unref(p.done);
}

static int inserted=0,removed=0;
static void text_change(AtkText*,int offset,int length,const char *value,gpointer data) {
    g_assert_cmpint(offset,==,1);
    g_assert_cmpint(length,==,1);
    g_assert_cmpstr(value,==,data==&inserted ? "β" : "λ");
    ++*static_cast<int*>(data);
}
static int verify() {
    if (!g_getenv("AT_SPI_BUS_ADDRESS")) return 5;
    View v;
    v.width=500;v.height=400;v.batch_drafts=true;
    v.live_channel=goo_live_start([](void*) { return 1; },nullptr);
    g_assert_nonnull(v.live_channel);
    for(int i=0;i<500 && !goo_live_enabled(v.live_channel);++i) g_usleep(10000);
    g_assert_true(goo_live_enabled(v.live_channel));
    auto add=[&](const char* name,const char* kind) -> Item& {
        Item &item=v.items.emplace_back();
        item.action=item.enabled=true;
        item.id=item.label=name;item.kind=kind;item.w=item.h=120;
        return item;
    };
    add("Email","input").value="Aλ🌐B";
    add("PIN","otp-input").value="0909";
    add("Popup","combobox").expanded=false;
    Item& slider=add("Gain","slider");
    slider.value="42";slider.maximum=100;
    Item& secondary=add("Cell","button");
    secondary.tab_entry=false;
    g_assert_cmpint(View::accessible_role(secondary),==,GOO_BUTTON);
    secondary.label.clear();
    g_assert_cmpint(View::accessible_role(secondary),==,-1);
    add("Delivery","radio").tab_entry=false;
    add("Read","textarea").read_only=true;
    add("Grab","button").interaction="drag";
    add("Password","input").masked=true;
    v.items.back().value="private";
    Json tab={{"kind","button"},{"id","tab"},{"role","tab"},{"action",true},{"label","Files"},{"tabStop",false},{"x",0},{"y",0},{"w",90},{"h",16}};
    g_assert_true(decode_item(tab,v.items.emplace_back()));
    v.focus_on(&v.items.front());
    v.anchor=1;v.caret=7;v.sync_accessibility();
    g_assert_cmpint(v.accessible_rows.size(),==,8);
    g_assert_true(v.accessible_rows.at(1).value.empty());
    g_assert_true(v.accessible_rows.at(6).value.empty());
    inspect([](AtkObject *window) {
        g_assert_cmpint(atk_object_get_n_accessible_children(window),==,8);
        AtkRole roles[]={ATK_ROLE_ENTRY,ATK_ROLE_PASSWORD_TEXT,ATK_ROLE_COMBO_BOX,ATK_ROLE_SLIDER,
                         ATK_ROLE_RADIO_BUTTON,ATK_ROLE_ENTRY,ATK_ROLE_PASSWORD_TEXT,ATK_ROLE_PAGE_TAB};
        for(int i=0;i<8;++i) {
            AtkObject *child=atk_object_ref_accessible_child(window,i);
            g_assert_cmpint(atk_object_get_role(child),==,roles[i]);
            g_assert_cmpint(ATK_IS_TEXT(child),==,roles[i]==ATK_ROLE_ENTRY);
            g_assert_cmpint(ATK_IS_VALUE(child),==,roles[i]==ATK_ROLE_SLIDER);
            AtkStateSet *states=atk_object_ref_state_set(child);
            g_assert_cmpint(atk_state_set_contains_state(states,ATK_STATE_CHECKABLE),==,i==4);
            if(i==5) g_assert_true(atk_state_set_contains_state(states,ATK_STATE_READ_ONLY));
            g_object_unref(states);
            if(i==0) {
                AtkText *text=ATK_TEXT(child);
                gint lo=0,hi=0;
                g_assert_cmpint(atk_text_get_character_count(text),==,4);
                g_assert_cmpint(atk_text_get_caret_offset(text),==,3);
                gchar *selected=atk_text_get_selection(text,0,&lo,&hi);
                g_assert_cmpstr(selected,==,"λ🌐");g_free(selected);
                g_assert_cmpint(lo,==,1);g_assert_cmpint(hi,==,3);
                g_assert_false(atk_text_set_selection(text,0,2,7));
                g_assert_true(atk_text_set_selection(text,0,3,2));
                g_signal_connect(text,"text-insert",G_CALLBACK(text_change),&inserted);
                g_signal_connect(text,"text-remove",G_CALLBACK(text_change),&removed);
            }
            g_object_unref(child);
        }
    });
    bool redraw=false;
    g_assert_true(v.handle_accessibility(redraw));
    g_assert_cmpint(v.anchor,==,7);g_assert_cmpint(v.caret,==,3);
    v.items.front().value="Aβ🌐B";
    g_assert_true(v.report_editor_selection());
    inspect([](AtkObject *window) {
        g_assert_cmpint(inserted,==,1);
        g_assert_cmpint(removed,==,1);
        AtkObject *slider=atk_object_ref_accessible_child(window,3);
        gdouble n;gchar *display=nullptr;
        atk_value_get_value_and_text(ATK_VALUE(slider),&n,&display);
        g_assert_cmpfloat(n,==,42);g_assert_cmpstr(display,==,"42");g_free(display);
        AtkRange *range=atk_value_get_range(ATK_VALUE(slider));
        g_assert_cmpfloat(atk_range_get_upper_limit(range),==,100);atk_range_free(range);
        atk_value_set_value(ATK_VALUE(slider),77);
        g_object_unref(slider);
    });
    g_assert_true(v.handle_accessibility(redraw));
    g_assert_cmpstr(v.items.at(3).value.c_str(),==,"77");
    inspect([](AtkObject *window) {
        AtkObject *slider=atk_object_ref_accessible_child(window,3);
        atk_value_set_value(ATK_VALUE(slider),9);
        g_object_unref(slider);
    });
    v.modal=true;
    g_assert_true(v.handle_accessibility(redraw));
    g_assert_cmpstr(v.items.at(3).value.c_str(),==,"77");
    inspect([](AtkObject *window) { g_assert_cmpint(atk_object_get_n_accessible_children(window),==,0); });
    g_print("ATK roles, protected fields, Unicode selection, slider values and stale modal actions passed\n");
    return 0;
}

int main(int argc,char** argv)
{
    if (argc!=2) return 2;
    if (!strcmp(argv[1],"--verify")) return verify();
    std::ifstream file(argv[1]);
    std::string line,record;
    while (std::getline(file,line)) record=line;
    const Json frame=Json::parse(record);
    View view;
    view.width=1000;view.height=900;
    Item* target=nullptr;
    for (const auto& node:frame.at("items")) {
        Item item{};
        if (!decode_item(node,item)) return 3;
        view.items.push_back(std::move(item));
    }
    for (auto& i:view.items) if (i.id=="component-choice/checkbox/updates") target=&i;
    if (!target) return 4;
    target->value="false";
    Json result={{"preparedItems",view.items.size()},{"dormant",timings(view,*target,false)}};
    const char* address=std::getenv("AT_SPI_BUS_ADDRESS");
    if (!address) return 5;
    const std::string private_bus(address);
    unsetenv("AT_SPI_BUS_ADDRESS");
    view.live_channel=goo_live_start([](void*){return 1;},nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (!view.live_channel || goo_live_enabled(view.live_channel)) return 5;
    result["desktopAccessibilityOff"]=timings(view,*target,false);
    goo_live_stop(view.live_channel);
    setenv("AT_SPI_BUS_ADDRESS",private_bus.c_str(),1);
    view.live_channel=goo_live_start([](void*){return 1;},nullptr);
    const auto deadline=Clock::now()+std::chrono::seconds(5);
    while (!goo_live_enabled(view.live_channel) && Clock::now()<deadline) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (!goo_live_enabled(view.live_channel)) return 5;
    sample(view);
    result["controls"]=view.accessible_rows.size();
    result["unchanged"]=timings(view,*target,false);
    result["toggle"]=timings(view,*target,true);
    std::cout<<result.dump()<<std::endl;
}
