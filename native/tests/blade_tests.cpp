#include "../src/blade_controller.hpp"
#include <functional>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>
namespace b=shinso::blade;
int checks=0;
void check(bool value,const char* text){++checks;if(!value)throw std::runtime_error(text);}
struct Engine {
    struct Resources{bool available=true;bool valid()const{return available;}};
    b::Observation out{true,true,true,false,true,b::Form::base,2,100,200,1};
    std::vector<bool> requests,events;
    std::vector<int> tokens;std::vector<b::TransitionLog> logs;
    std::vector<b::EdgeRecord> edges;std::uint64_t lost=0;
    std::vector<std::string> statuses;
    std::function<void()> onEvent,onEquip;
    bool immediate=true,throwEquip=false,throwEvent=false,throwObserve=false,throwLog=false;
    int observes=0;std::int64_t stamp=1;
    std::int64_t clock(){return ++stamp;}
    b::Observation observe(const Resources&,bool){++observes;if(throwObserve)throw std::runtime_error("observe");out.qpc=clock();out.equippedId=out.equipped==b::Form::extended?0x862:0x858;return out;}
    std::uint32_t targetId(const Resources&,bool extended)const{return extended?0x862:0x858;}
    void equip(const Resources&,bool extended){check(out.onMain,"equip is game-thread only");requests.push_back(extended);if(onEquip)onEquip();if(throwEquip)throw std::runtime_error("uncertain equip");if(immediate)out.equipped=extended?b::Form::extended:b::Form::base;}
    void event(const Resources&,bool extended,int token){check(out.onMain,"event is game-thread only");if(throwEvent)throw std::runtime_error("event");events.push_back(extended);tokens.push_back(token);if(onEvent)onEvent();}
    void logEdge(const b::EdgeRecord& e,std::uint64_t dropped){edges.push_back(e);lost=dropped;}
    void logStatus(int,std::uint64_t,const char* value){statuses.emplace_back(value);}
    void log(const b::TransitionLog& t){if(throwLog)throw std::runtime_error("log");logs.push_back(t);}
};
struct F {
    Engine e;b::Controller<Engine> c{e};int token=c.begin({},1,.25f);
    void run(double now){c.service(c.key(),now,static_cast<std::int64_t>(now*1000000),99);}
    void sample(bool down,double now){c.sample(c.key(),down,now,static_cast<std::int64_t>(now*1000000),77);}
    void arm(){run(1);sample(false,1.001);}
    void extend(){arm();sample(true,1.01);run(1.01);run(1.02);}
};
void basic(){
    F f;check(f.token==1,"positive float-exact generation");check(f.c.begin({},1,.25f)<0,"one session only");
    f.arm();const auto observations=f.e.observes;f.sample(true,1.01);
    check(f.e.observes==observations && f.e.requests.empty() && f.e.events.empty(),"input callback policy does no actor work");
    f.run(1.01);check(f.e.requests==std::vector<bool>{true} && f.e.events==std::vector<bool>{true},"one extend request and mod event");
    check(f.e.tokens[0]==f.token,"event generation equals Begin token");
    check(f.c.state(f.token)&b::pending,"request return not completion proof");f.run(1.02);
    check(f.e.logs.size()==1 && f.e.logs[0].eventSent && f.e.logs[0].readback>0,"one final log per transition");
    check(f.e.logs[0].requestedForm==0x862 && f.e.logs[0].returnForm==0x862 && f.e.logs[0].readbackForm==0x862,"actual form IDs accompany independent request/return/readback timestamps");
    check(f.e.logs[0].input.edgeThread==77 && f.e.logs[0].input.edgeQpc==1010000,"edge QPC/thread preserved");
    check(f.e.logs[0].serviceThread==99 && f.e.logs[0].node==100 && f.e.logs[0].body==200,"service and independent node/body observations");
    f.sample(false,1.03);f.run(1.03);check(f.e.requests.size()==1,"250ms debounce holds quick release");
    f.run(1.259);check(f.e.requests.size()==1,"strict debounce before endpoint");f.run(1.26);
    check(f.e.requests==std::vector<bool>({true,false}) && f.e.events==std::vector<bool>({true,false}),"pending release honored at debounce endpoint");f.run(1.27);
    check(f.e.logs.size()==2 && f.c.baseConfirmed(f.token),"retraction readback/base ack");
    check(f.c.end(f.token),"end accepted");f.run(1.28);check(f.c.state(f.token)==0 && f.c.end(f.token),"base cleanup idempotent");
    check(f.c.state(100)<0,"unknown token rejected");
}
void pendingRelease(){
    F f;f.arm();f.e.immediate=false;f.sample(true,1.01);f.run(1.01);
    f.sample(false,1.02);f.run(1.3);check(f.e.requests.size()==1,"do not issue a no-op base request before queued extension is observed");
    f.e.out.equipped=b::Form::extended;f.run(1.31);check(f.e.requests==std::vector<bool>({true,false}),"release survives delayed extension/readback");
    f.e.out.equipped=b::Form::base;f.run(1.32);check(f.c.baseConfirmed(f.token),"delayed base acknowledged");
    F g;g.arm();g.e.immediate=false;g.sample(true,1.01);g.run(1.01);g.run(3.02);
    check(g.c.state(g.token)==-2 && !g.c.baseConfirmed(g.token),"readback timeout reports Papyrus reconciliation");
    check(g.e.requests.size()==1 && g.e.logs.size()==1,"no uncertain equip replay");
    g.run(4);check(g.e.requests.size()==1,"failed controller relinquishes native writes");
}
void lifecycle(){
    for(int mode=0;mode<5;++mode){
        F f;f.extend();const auto stale=f.c.key();
        if(mode==0)check(f.c.suspend(f.token,true),"suspend accepted");
        if(mode==1)f.c.end(f.token);
        if(mode==2)f.e.out.menu=true;
        if(mode==3)f.e.out.connected=false;
        if(mode==4)f.e.out.alive=false;
        f.run(1.03);check(f.e.requests==std::vector<bool>({true,false}),"suspend/end/menu/disconnect/death retract bypasses user debounce");f.run(1.04);
        check(f.c.baseConfirmed(f.token),"base confirmed after safety retraction");
        if(mode<2){const auto n=f.e.observes;f.c.service(stale,1.05,1050000,99);check(f.e.observes==n,"stale control task touches no engine");}
    }
    {F f;f.extend();f.run(1.6);f.run(1.61);check(f.e.requests.back()==false,"500ms stale-input watchdog retracts");
     f.sample(true,1.62);f.run(1.62);check(f.e.requests.size()==2,"held button cannot defeat watchdog latch");
     f.sample(false,1.63);f.sample(true,1.64);f.run(1.9);check(f.e.requests.back()==true,"release then press rearms");}
    {F f;f.extend();auto old=f.c.key();f.c.worldReset();check(f.c.state(f.token)==-3,"world reset reports loaded-world Papyrus reconciliation");
     const auto n=f.e.requests.size();f.c.service(old,2,2000000,99);check(f.e.requests.size()==n,"world stale task cannot mutate replacement player");
     const auto newer=f.c.begin({},2,.25f);check(newer>f.token,"session token never reused after load");
     check(!f.c.sample(old,true,2,2000000,77),"old input generation rejected");}
    {F f;f.extend();f.c.suspend(f.token,true);f.run(1.03);f.run(1.04);auto stale=f.c.key();f.c.suspend(f.token,false);f.sample(true,1.05);f.run(1.3);
     check(f.e.requests.back()==true,"resume fresh held sample behaves like current Papyrus polling");auto n=f.e.observes;f.c.service(stale,1.31,1310000,99);check(f.e.observes==n,"suspend generation invalidates stale tasks");}
    {F f;f.extend();f.e.out.device=5;f.run(1.03);check(f.e.requests.back()==false,"controller role replacement requires a release");}
}
void faults(){
    {F f;f.e.out.onMain=false;f.run(1);check(f.e.requests.empty() && f.e.events.empty() && f.c.state(f.token)==-2,"wrong-thread service never writes");}
    {F f;f.e.out.equipped=b::Form::other;f.run(1);check(f.e.requests.empty() && f.c.state(f.token)==-2,"unrelated equipped form untouched and reported");}
    {F f;f.arm();f.e.throwEquip=true;f.sample(true,1.01);f.run(1.01);f.run(2);check(f.e.requests.size()==1 && f.e.events.empty() && f.c.state(f.token)==-2,"uncertain equip not retried or announced");}
    {F f;f.arm();f.e.throwEvent=true;f.sample(true,1.01);f.run(1.01);check(f.c.state(f.token)==-2 && f.e.logs.size()==1,"event failure reported, no retry");}
    {F f;f.e.onEvent=[&]{check(f.c.state(f.token)>0,"event subscriber can reenter State without deadlock");};f.extend();}
    {F f;f.arm();f.e.throwLog=true;f.sample(true,1.01);f.run(1.01);f.run(1.02);check(f.c.state(f.token)&b::extendedObserved,"logging failure cannot alter swap state");}
    {F f;auto k=f.c.key();check(!f.c.sample(k,true,std::numeric_limits<double>::quiet_NaN(),0,0),"invalid clock rejected");check(f.c.begin({},1,-1)<0,"invalid debounce rejected");}
}
void edgeCases(){
    {F f;f.arm();f.e.onEquip=[&]{f.e.out.valid=false;};f.sample(true,1.01);f.run(1.01);check(f.c.state(f.token)==-2 && f.e.events.empty(),"post-request unload/change does not announce a stale transition");}
    {F f;f.arm();f.e.onEquip=[&]{f.sample(false,1.011);};f.sample(true,1.01);f.run(1.01);f.run(1.27);f.run(1.28);check(f.e.requests==std::vector<bool>({true,false}),"reentrant input during equip never blocks or loses release");}
    {F f;f.arm();f.sample(true,1.01);f.sample(false,1.02);f.run(1.03);check(f.e.requests.empty() && f.e.edges.size()==2,"quick tap records both input edges");}
    {F f;f.arm();for(int i=0;i<100;++i)f.sample((i%2)==0,1.01+i*.0001);f.run(1.1);check(f.e.edges.size()==32 && f.e.lost==68,"bounded edge buffer reports diagnostic loss");}
}
void coalescing(){
    b::Coalescer q;std::vector<std::function<void()>> tasks;int runs=0;
    auto post=[&](auto task){tasks.emplace_back(task);};
    auto run=[&](b::Key){++runs;check(!q.request({1,1,2},post,[](auto){}),"no recursive task enqueue while consumer drains");};
    for(int i=0;i<1000;++i)q.request({1,1,2},post,run);
    check(tasks.size()==1 && q.queued(),"thousand edges coalesce into one task");tasks.front()();tasks.clear();
    check(runs==1 && !q.queued(),"queue flag released after task returns");
    try{q.request({1,1,2},[](auto){throw std::runtime_error("post");},run);}catch(...){}
    check(!q.queued(),"failed enqueue releases gate");
    check(!q.request({},post,run),"inactive session never enqueues");
    F f;f.arm();std::vector<std::thread> threads;
    for(int n=0;n<4;++n)threads.emplace_back([&,n]{for(int i=0;i<100;++i){auto k=f.c.key();f.c.sample(k,(i%2)!=0,2.+n*.001,2000000+i,static_cast<unsigned>(n));}});
    for(auto& t:threads)t.join();check(f.e.requests.empty(),"concurrent input samples never call engine");
}
void scanIdentity(){
    {F f;check(f.c.scanStamp(f.token,1)==0,"base never admits a scan");f.extend();
     auto a=f.c.scanStamp(f.token,1.02);check(a>0,"observed extension admits scan");
     auto observations=f.e.observes;auto requests=f.e.requests.size();
     check(f.c.scanStamp(f.token,1.021)==a,"same extension stable stamp");
     check(f.e.observes==observations && f.e.requests.size()==requests,"getter calls no engine");
     check(f.c.scanStamp(f.token+1,1.021)==0,"foreign session rejected");
     f.sample(false,1.03);check(f.c.scanStamp(f.token,1.03)==0,"release cancels before debounce/service");
     f.sample(true,1.04);auto b=f.c.scanStamp(f.token,1.04);
     check(b>a && f.e.requests.size()==1,"quick re-press new identity even without swap");
     f.sample(false,1.05);f.run(1.27);f.run(1.28);
     check(f.c.scanStamp(f.token,1.28)==0,"base after retract cannot revive old work");
     f.sample(true,1.53);f.run(1.53);check(f.c.scanStamp(f.token,1.53)==0,"pending equip not scan-ready");
     f.run(1.54);check(f.c.scanStamp(f.token,1.54)>b,"subsequent extension works");}
    {F f;f.extend();auto a=f.c.scanStamp(f.token,1.02);f.c.suspend(f.token,true);
     check(f.c.scanStamp(f.token,1.03)==0,"suspend immediate cancellation");
     f.c.suspend(f.token,false);check(f.c.scanStamp(f.token,1.04)>a,"resume epoch never reuses stamp");
     f.c.end(f.token);check(f.c.scanStamp(f.token,1.04)==0,"end invalidates before service");}
    {F f;f.extend();auto a=f.c.scanStamp(f.token,1.02);auto old=f.token;f.c.worldReset();
     check(f.c.scanStamp(old,1.03)==0,"load invalidates scans");f.e.out.equipped=b::Form::base;
     f.token=f.c.begin({},2,.25f);f.run(2);f.sample(false,2.001);f.sample(true,2.01);f.run(2.01);f.run(2.02);
     check(f.c.scanStamp(f.token,2.02)>a && f.c.scanStamp(old,2.02)==0,"new activation works, old rejected");}
    {F f;f.extend();check(f.c.scanStamp(f.token,1.52)==0,"stale controller input rejected without watchdog pass");
     check(f.c.scanStamp(f.token,std::numeric_limits<double>::quiet_NaN())==0,"invalid time rejected");
     f.c.dispatchFailure(f.c.key());check(f.c.scanStamp(f.token,1.03)==0,"fault rejects scans");}
    for(int mode=0;mode<3;++mode){F f;f.extend();
     if(mode==0)f.e.out.menu=true;if(mode==1)f.e.out.connected=false;if(mode==2)f.e.out.alive=false;
     f.run(1.03);check(f.c.scanStamp(f.token,1.03)==0,"menu disconnect death reject scans");}
    {F f;f.extend();auto stamp=f.c.scanStamp(f.token,1.02);std::atomic_bool good=true;
     std::vector<std::thread> threads;
     for(int j=0;j<4;++j)threads.emplace_back([&]{for(int i=0;i<1000;++i)if(f.c.scanStamp(f.token,1.03)!=stamp)good=false;});
     for(auto& t:threads)t.join();check(good,"concurrent getters stable without engine calls");}
}
int main(){try{scanIdentity();basic();pendingRelease();lifecycle();faults();coalescing();edgeCases();std::cout<<checks<<" blade production-controller checks passed (fake engine; no game)\n";return 0;}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
