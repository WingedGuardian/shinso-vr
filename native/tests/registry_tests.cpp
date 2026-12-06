#include "../src/registry.hpp"
#include <atomic>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

namespace r = shinso::registry;
int checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
struct Row {
    int id = 0;
    double distance = 0;
    bool present = true, source = false, resolved = true, deleted = false;
    bool loaded = true, dead = false, high = true, process = true, combat = false;
    r::Reason reason = r::Reason::pending;
};
void registration() {
    Row a;
    for (double radius : {150., 1500., 4000.}) {
        a.distance = radius - .01; check(r::registration(a,true,radius,false)==r::Reason::registered,"inside radius");
        a.distance = radius; check(r::registration(a,true,radius,false)==r::Reason::registered,"inclusive radius");
        a.distance = radius + .01; check(r::registration(a,true,radius,false)==r::Reason::outsideRadius,"outside radius");
    }
    a = {}; a.source = true; check(r::registration(a,true,4000,false)==r::Reason::source,"source excluded");
    a = {}; a.present = false; check(r::registration(a,true,4000,false)==r::Reason::none,"None skipped");
    a = {}; check(r::registration(a,true,4000,true)==r::Reason::duplicate,"duplicate skipped");
    a.loaded = false; check(r::registration(a,true,4000,false)==r::Reason::unloaded,"unloaded nearby skipped");
    check(r::registration(a,false,0,false)==r::Reason::registered,"array retains unloaded cleanup targets");
    a = {}; a.dead = true; check(r::registration(a,true,4000,false)==r::Reason::registered,"dead retained for cleanup");
    a.resolved = false; check(r::registration(a,true,4000,false)==r::Reason::unresolved,"invalid handle skipped");
    a = {}; a.deleted = true; check(r::registration(a,true,4000,false)==r::Reason::deleted,"deleted skipped");
    a = {}; a.distance = std::numeric_limits<double>::quiet_NaN();
    check(r::registration(a,true,4000,false)==r::Reason::invalidPosition,"NaN position skipped");
    check(!r::inRadius(1,-1),"negative radius");
    check(!r::inRadius(1,std::numeric_limits<double>::infinity()),"infinite radius");
    std::cout << "registration boundaries/guards passed\n";
}
void release() {
    std::vector<Row> rows(8);
    for (int i=0;i<8;++i) { rows[i].id=i; rows[i].distance=80.-i*10.; }
    rows[1].dead=true; rows[2].loaded=false; rows[3].high=false; rows[4].process=false;
    rows[5].resolved=false; rows[6].deleted=true;
    std::vector<int> events;
    r::nearestFirst(rows);
    std::int32_t count=0;
    r::release<Row>(rows,true,
        [&](Row& a){ events.push_back(a.id*10+1); },
        [&](Row& a){ events.push_back(a.id*10+2); },
        [&](Row& a){ events.push_back(a.id*10+3); },
        [&](Row& a){ events.push_back(a.id*10+4); },count);
    check(count==2,"only two eligible pushes");
    check(events==std::vector<int>({73,71,72,73,74,63,43,41,42,43,33,31,32,33,23,21,22,23,13,3,1,2,3,4}),
        "nearest-first and per-target wake/unpin/refresh/push order");
    check(rows[6].reason==r::Reason::releasedDead,"dead skipped without any effects");
    check(rows[5].reason==r::Reason::releasedUnloaded,"unloaded released without push");
    check(rows[4].reason==r::Reason::releasedNonHigh,"nonHigh released without push");
    check(rows[3].reason==r::Reason::releasedNoProcess,"no process released without push");
    check(rows[2].reason==r::Reason::unresolved,"unresolved not dereferenced");
    check(rows[1].reason==r::Reason::deleted,"deleted not mutated");
    rows = std::vector<Row>(3); events.clear(); count=0;
    r::release<Row>(rows,false,[&](Row&){events.push_back(1);},[&](Row&){events.push_back(2);},
        [](Row&){},[&](Row&){events.push_back(3);},count);
    check(count==0 && events==std::vector<int>({1,2,1,2,1,2}),"cancellation releases with no push");
    for (const auto& a:rows) check(a.reason==r::Reason::releasedNoPush,"cancel reason");
    rows = std::vector<Row>(1); count=0;
    r::release<Row>(rows,true,[](Row&){},[](Row&){},[](Row& a){a.dead=true;},[](Row&){},count);
    check(count==0 && rows[0].reason==r::Reason::releasedDead,"revalidate after wake/unpin");
    rows = std::vector<Row>(3); count=0;
    try {
        r::release<Row>(rows,true,[](Row&){},[](Row&){},[](Row&){},
            [](Row& a){if(a.id==2)throw std::runtime_error("fixture");},count);
    } catch(...) { check(false,"unconfigured fault"); }
    rows[1].id=2; count=0;
    try { r::release<Row>(rows,true,[](Row&){},[](Row&){},[](Row&){},
        [](Row& a){if(a.id==2)throw std::runtime_error("fixture");},count);
        check(false,"fault must propagate to native catch");
    } catch(const std::runtime_error&) { check(count==1,"partial push prefix preserved"); }
    rows={{.id=0,.distance=2},{.id=1,.distance=2},{.id=2,.distance=1},
          {.id=3,.distance=std::numeric_limits<double>::quiet_NaN()}};
    r::nearestFirst(rows);
    check(rows[0].id==2 && rows[1].id==0 && rows[2].id==1 && rows[3].id==3,"stable ties/NaN last");
    rows.clear();count=0;
    r::release<Row>(rows,true,[](Row&){},[](Row&){},[](Row&){},[](Row&){},count);
    check(count==0,"empty release");
    std::cout << "release order/cancellation/dead/unloaded/nonHigh/fault passed\n";
}
void lifecycle() {
    r::Registry<int> state;
    state.replace({1,2,3},1000);
    check(state.recentPending(1000,1000),"same instant duplicate");
    check(state.recentPending(3999,1000),"less than three seconds");
    check(!state.recentPending(4000,1000),"three seconds is replaceable");
    check(!state.recentPending(4001,1000),"stale list replaceable");
    check(!state.recentPending(999,1000),"QPC reversal not recent");
    check(!state.recentPending(1000,0),"invalid frequency");
    state.ignored()=true;check(state.activeIgnored,"active ignored flag");
    state.beginRelease();
    check(state.active.empty() && state.last==std::vector<int>({1,2,3}),"move to last released");
    check(state.forIgnore()==state.last && state.ignored(),"unignore uses last and its flag");
    check(!state.recentPending(1001,1000),"release opens registration");
    // Production guards the empty list before beginRelease, preserving the cleanup copy.
    if(!state.active.empty())state.beginRelease();
    check(state.last.size()==3,"repeat release preserves last copy");
    state.ignored()=false;check(!state.lastIgnored,"last unignored");
    state.replace({4},2000);check(!state.activeIgnored && state.last.size()==3,"new active flags reset");
    state.beginRelease();check(state.last==std::vector<int>({4}),"next release replaces last");
    for(const char* event:{"load","revert","new-game"}) {
        state.replace({1},1000);state.activeIgnored=true;state.last={2};state.lastIgnored=true;
        state.clear();
        check(state.active.empty() && state.last.empty(),event);
        check(state.registeredAt==0 && !state.activeIgnored && !state.lastIgnored,"reset all state");
    }
    std::cout << "registry lifetime/three-second guard/cleanup-copy passed\n";
}
void alarms() {
    std::vector<Row> rows(5); rows[1].combat=true;rows[2].dead=true;rows[3].resolved=false;rows[4].deleted=true;
    std::int32_t count=0;int actual=0;
    r::alarm<Row>(rows,[&](Row&){++actual;},count);
    check(count==1 && actual==1,"alarm only alive noncombat resolved actors");
    check(rows[1].reason==r::Reason::inCombat,"combat skipped");
    check(rows[2].reason==r::Reason::dead,"dead skipped");
    check(rows[3].reason==r::Reason::unresolved,"unresolved alarm skipped");
    check(rows[4].reason==r::Reason::deleted,"deleted alarm skipped");
    std::cout << "alarm guards passed\n";
}
void concurrency() {
    for(int round=0;round<10;++round) {
        std::mutex mutex;r::Registry<int> state;
        int registrations=0,ignores=0,releases=0,pushes=0;
        std::vector<std::thread> threads;
        for(int i=0;i<41;++i)threads.emplace_back([&]{
            std::lock_guard lock(mutex);
            if(!state.recentPending(1000,1000)){state.replace({1,2,3},1000);++registrations;}
            if(!state.ignored()){state.ignored()=true;++ignores;}
        });
        for(auto& t:threads)t.join();threads.clear();
        check(registrations==1 && ignores==1,"41 competing starts register/ignore once");
        for(int i=0;i<41;++i)threads.emplace_back([&]{
            std::lock_guard lock(mutex);
            if(!state.active.empty()){pushes+=static_cast<int>(state.active.size());state.beginRelease();++releases;}
        });
        for(auto& t:threads)t.join();
        check(releases==1 && pushes==3 && state.last.size()==3,"41 competing finishes release once");
    }
    std::cout << "10 rounds of 41 competing starts/finishes passed (shared core + mutex)\n";
}
void logging() {
    r::NoopWindow window;
    check(!window.hasCounts() && !window.ready(100,1000),"initial window empty");
    window.add(1,1,1000);window.add(2,2,1000);window.add(3,99,1000);
    check(window.pending==1 && window.ignored==1 && window.empty==1,"all repeat types aggregated");
    check(window.first==1 && window.last==99 && window.window==0,"QPC window boundaries");
    check(!window.ready(99,1000) && window.ready(100,1000),"100ms rollover");
    window={};for(int i=0;i<40;++i)window.add(1,100+i,1000);
    check(window.pending==40 && window.window==1 && !window.ready(199,1000),"40-repeat one-window summary");
    check(window.ready(200,1000),"burst drain on next window");
    std::cout << "100ms no-op aggregation passed\n";
}
int main() {
    try { registration();release();lifecycle();alarms();concurrency();logging(); }
    catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
    std::cout<<checks<<" registry checks passed\n";
}
