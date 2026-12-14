// Measure the renderer-thread semantic projection on an actual prepared scene.
// Run with the native bridge object, on the same private AT-SPI bus as the replay.
#include "scene.hpp"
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
int main(int argc,char** argv)
{
    if (argc!=2) return 2;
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
