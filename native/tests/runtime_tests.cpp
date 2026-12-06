// Compile the actual v3 callback implementation against an explicit fake engine.
// This checks native control flow, not SKSE ABI, engine scheduling or VR physics.
#include "../src/batch.hpp"
#include "../src/registry.hpp"
#include <fmt/format.h>
#include <atomic>
#include <iostream>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>

using DWORD = std::uint32_t;
struct LARGE_INTEGER { std::int64_t QuadPart = 0; };
void QueryPerformanceFrequency(LARGE_INTEGER* hz) { hz->QuadPart=1000000; }
std::atomic<std::int64_t> ticks{1000000};
std::int64_t qpc() noexcept { return ticks.fetch_add(1); }
DWORD GetCurrentThreadId() { return static_cast<DWORD>(std::hash<std::thread::id>{}(std::this_thread::get_id())); }
std::mutex logMutex;
std::vector<std::string> logs;
namespace spdlog {
template<class... T> void info(fmt::format_string<T...> pattern,T&&... args) {
    auto text=fmt::format(pattern,std::forward<T>(args)...);
    std::lock_guard lock(logMutex);logs.push_back(std::move(text));
}
}
namespace RE {
struct StaticFunctionTag {};
struct NiPoint3 { float x=0,y=0,z=0; };
template<class T> class NiPointer {
    T* p=nullptr;
public:
    NiPointer()=default; explicit NiPointer(T* v):p(v){}
    T* get() const {return p;} T* operator->() const {return p;}
    explicit operator bool()const{return p!=nullptr;}
};
enum class PROCESS_TYPE {kHigh,kMiddleHigh,kNone};
struct Actor;
std::map<std::uint32_t,Actor*> actors;
struct ActorHandle {
    std::uint32_t value=0;
    std::uint32_t native_handle() const{return value;}
    NiPointer<Actor> get()const {
        auto it=actors.find(value);return NiPointer<Actor>{it==actors.end()?nullptr:it->second};
    }
    bool operator==(const ActorHandle&)const=default;
};
struct TESObjectREFR {
    virtual ~TESObjectREFR()=default;
    NiPoint3 position;
    NiPoint3 GetPosition()const{return position;}
    template<class T> T* As(){return dynamic_cast<T*>(this);}
};
struct AIProcess { PROCESS_TYPE level=PROCESS_TYPE::kHigh;void KnockExplosion(Actor*,const NiPoint3&,float); };
struct Actor:TESObjectREFR {
    std::uint32_t form=0;
    bool loaded=true,dead=false,deleted=false,combat=false,ai=false,pinned=true;
    int wakes=0,unpins=0,pushes=0,alarms=0,combats=0;
    AIProcess process;
    struct Runtime { AIProcess* currentProcess=nullptr; } runtime{&process};
    ActorHandle GetHandle()const{return {form};}
    std::uint32_t GetFormID()const{return form;}
    bool IsDeleted()const{return deleted;} bool IsDead()const{return dead;}
    bool Is3DLoaded()const{return loaded;} bool IsInCombat()const{return combat;}
    PROCESS_TYPE GetProcessLevel()const{return runtime.currentProcess?runtime.currentProcess->level:PROCESS_TYPE::kNone;}
    Runtime& GetActorRuntimeData(){return runtime;}
    void EnableAI(bool v){ai=v;++wakes;}
    bool StartCombat(Actor*){combat=true;++combats;return true;}
};
std::vector<std::uint32_t> pushOrder;
void AIProcess::KnockExplosion(Actor* a,const NiPoint3&,float){++a->pushes;pushOrder.push_back(a->form);}
struct PlayerCharacter:Actor {
    static PlayerCharacter* player;
    static PlayerCharacter* GetSingleton(){return player;}
};
PlayerCharacter* PlayerCharacter::player=nullptr;
struct ProcessLists {
    std::vector<ActorHandle> highActorHandles,middleHighActorHandles;
    static ProcessLists lists;
    static ProcessLists* GetSingleton(){return &lists;}
};
ProcessLists ProcessLists::lists;
struct TaskQueueInterface {
    static inline bool fail = false;
    static bool ShouldUseTaskQueue(){if(fail)throw std::runtime_error("queue fixture");return true;}
};
}
namespace REL {
struct ID {std::uint64_t value;};struct Offset {std::uint64_t value;};
template<class Fn> struct Relocation {
    std::uint64_t value;
    explicit Relocation(ID id):value(id.value){}
    explicit Relocation(Offset offset):value(offset.value){}
    void operator()(RE::Actor* actor,bool pin)const {
        if(value!=36490 || pin)throw std::runtime_error("incorrect unpin binding");
        actor->pinned=false;++actor->unpins;
    }
    void operator()(void*,std::uint32_t,RE::Actor* actor)const {
        if(value!=0x986530)throw std::runtime_error("incorrect alarm binding");++actor->alarms;
    }
};
}
namespace SKSE {struct SerializationInterface {};}
struct PlanckInterface {
    std::set<RE::Actor*> ignored;
    int adds=0,removes=0;
    int throwBeforeAdd = 0;
    void AddIgnoredActor(RE::Actor* a){
        if(throwBeforeAdd && adds+1==throwBeforeAdd)throw std::runtime_error("API add fixture");
        ignored.insert(a);++adds;
    }
    void RemoveIgnoredActor(RE::Actor* a){ignored.erase(a);++removes;}
};
std::atomic<PlanckInterface*> planck{nullptr};
namespace {
#include "../src/registered_runtime.hpp"
}
int checks=0;
void check(bool ok,const char* reason){++checks;if(!ok)throw std::runtime_error(reason);}
struct Fixture {
    RE::PlayerCharacter player;
    RE::Actor a,b,c;
    PlanckInterface api;
    Fixture(){
        clearRegistry("FixtureReset");
        RE::actors.clear();RE::pushOrder.clear();RE::ProcessLists::lists={};
        player.form=0x14;a.form=0x100;b.form=0x101;c.form=0x102;
        RE::PlayerCharacter::player=&player;
        RE::actors={{player.form,&player},{a.form,&a},{b.form,&b},{c.form,&c}};
        a.position.x=4000;b.position.x=3999;c.position.x=4001;
        planck.store(&api);ticks.store(1000000);
        logs.clear();
    }
    ~Fixture(){cleanupRegistry("FixtureRevert");planck.store(nullptr);RE::actors.clear();}
};
void actualCallbacks(){
    Fixture f;auto& lists=RE::ProcessLists::lists;
    lists.highActorHandles={f.player.GetHandle(),{},f.a.GetHandle(),f.b.GetHandle()};
    lists.middleHighActorHandles={f.b.GetHandle(),f.c.GetHandle()};
    check(registerNearby(nullptr,&f.player,4000)==2,"actual nearby boundary/source/None/dedup");
    check(registerNearby(nullptr,&f.player,4000)==-2,"actual duplicate registration result");
    check(ignoreRegistered(nullptr,true)==2 && f.api.adds==2,"actual PLANCK ignore");
    check(ignoreRegistered(nullptr,true)==-2 && f.api.adds==2,"actual duplicate ignore no effects");
    check(wakeRegistered(nullptr)==2 && f.a.pinned,"wake leaves pins unchanged");
    f.a.dead=true;
    check(releaseRegistered(nullptr,&f.player,10,true)==1,"actual release excludes dead");
    check(f.a.unpins==0 && f.b.unpins==1 && f.a.pinned,"dead left pinned and untouched at release");
    check(RE::pushOrder==std::vector<std::uint32_t>({f.b.form}),"only eligible target pushed");
    for(int i=0;i<40;++i)check(releaseRegistered(nullptr,&f.player,10,true)==0,"repeat release zero");
    check(f.a.unpins==0 && registered.last.size()==2,"repeat release preserves cleanup");
    check(ignoreRegistered(nullptr,false)==2 && f.api.ignored.empty(),"actual last-released unignore");
    check(alarmRegistered(nullptr,&f.player)==1 && f.b.alarms==1 && f.b.combat,"actual alarm dead skip");
    check(alarmRegistered(nullptr,&f.player)==0 && f.b.alarms==1,"actual in-combat skip");
    ticks.fetch_add(100000);wakeRegistered(nullptr);
    bool sawSummary=false,sawPush=false;
    for(const auto& line:logs){
        if(line.find("RegisteredNoops")!=std::string::npos && line.find("empty_release=40")!=std::string::npos)sawSummary=true;
        if(line.find("ReleaseRegistered")!=std::string::npos && line.find("skipped-dead")!=std::string::npos)sawPush=true;
    }
    check(sawSummary && sawPush,"actual summary and per-target logs emitted");
}
void absentCancelAndReset(){
    Fixture f;planck.store(nullptr);
    check(registerTargets(nullptr,{nullptr,&f.player,&f.a,&f.a,&f.b})==2,"array guards");
    check(ignoreRegistered(nullptr,true)==-1 && !registered.activeIgnored,"absent PLANCK -1 without marking ignored");
    f.a.loaded=false;f.b.process.level=RE::PROCESS_TYPE::kMiddleHigh;
    check(releaseRegistered(nullptr,&f.player,10,true)==0,"actual unloaded/nonHigh not pushed");
    check(f.a.unpins==1 && f.b.unpins==1,"unloaded/nonHigh released");
    check(ignoreRegistered(nullptr,false)==-1,"absent PLANCK last-copy removal -1");
    check(registerTargets(nullptr,{&f.a,&f.b})==2,"array retains unloaded");
    check(releaseRegistered(nullptr,nullptr,std::numeric_limits<float>::quiet_NaN(),false)==0,"cancel accepts missing source/force");
    check(f.a.unpins==2 && f.b.unpins==2 && registered.active.empty(),"cancel effects and state");
    registerTargets(nullptr,{&f.a});
    check(releaseRegistered(nullptr,nullptr,10,true)==0 && !registered.active.empty(),"invalid push source retains cleanup path");
    check(releaseRegistered(nullptr,&f.player,0,true)==0 && !registered.active.empty(),"invalid force retains list");
    revertRegistry(nullptr);
    check(registered.active.empty() && registered.last.empty(),"actual revert callback clears both");
    registerTargets(nullptr,{&f.a});clearRegistry("RegistryLoadOrNewGame");
    check(registered.active.empty() && registered.last.empty(),"actual load handler clears both");
    check(wakeRegistered(nullptr)==0 && alarmRegistered(nullptr,&f.player)==0,"empty calls return zero");
    RE::TaskQueueInterface::fail=true;
    check(wakeRegistered(nullptr)==0,"queue diagnostic exception contained before callback body");
    RE::TaskQueueInterface::fail=false;
}
void actualConcurrency(){
    Fixture f;RE::ProcessLists::lists.highActorHandles={f.a.GetHandle(),f.b.GetHandle()};
    std::atomic<int> accepted=0,excluded=0,pushed=0;
    std::vector<std::thread> workers;
    for(int i=0;i<41;++i)workers.emplace_back([&]{
        if(registerNearby(nullptr,&f.player,4000)==2)++accepted;
        if(ignoreRegistered(nullptr,true)==2)++excluded;
    });
    for(auto& w:workers)w.join();workers.clear();
    check(accepted==1 && excluded==1 && f.api.adds==2,"actual callback 41-way register/ignore race");
    for(int i=0;i<41;++i)workers.emplace_back([&]{if(releaseRegistered(nullptr,&f.player,10,true)==2)++pushed;});
    for(auto& w:workers)w.join();
    check(pushed==1 && f.a.pushes==1 && f.b.pushes==1,"actual callback 41-way release race");
    check(ignoreRegistered(nullptr,false)==2 && f.api.removes==2,"concurrent release cleanup retained");
    ticks.store(5000000);
    check(registerNearby(nullptr,&f.player,4000)==2,"new registration after release");
    ticks.store(8000100);
    check(registerNearby(nullptr,&f.player,4000)==2,"pending list replaceable at three seconds");
}
void deadActorsUntouched(){
    for(bool push:{false,true}) {
        Fixture f;f.a.dead=true;
        registerTargets(nullptr,{&f.a});
        check(wakeRegistered(nullptr)==0 && f.a.wakes==0,"dead wake has no EnableAI");
        check(releaseRegistered(nullptr,&f.player,10,push)==0,"dead release/cancel pushes zero");
        check(f.a.wakes==0 && f.a.unpins==0 && f.a.pushes==0 && f.a.pinned,"dead actor has no mutator calls");
        bool sawDead=false;
        for(const auto& line:logs)if(line.find("skipped-dead")!=std::string::npos)sawDead=true;
        check(sawDead,"dead actor logged skipped-dead");
    }
    Fixture f;f.a.dead=true;f.b.position.x=10;f.c.position.x=20;
    registerTargets(nullptr,{&f.c,&f.a,&f.b});
    check(releaseRegistered(nullptr,&f.player,10,true)==2,"mixed dead/living release");
    check(RE::pushOrder==std::vector<std::uint32_t>({f.b.form,f.c.form}),"living actors nearest first");
    check(f.a.wakes==0 && f.a.unpins==0 && f.a.pushes==0,"mixed corpse untouched");
}
void transitionCleanup(){
    {
        Fixture f;registerTargets(nullptr,{&f.a,&f.b});ignoreRegistered(nullptr,true);
        check(cleanupRegistry("RegistryPreLoad")==2 && f.api.removes==2 && f.api.ignored.empty(),"preload removes active exclusions");
        check(registered.active.empty() && registered.last.empty() && planckApplied.empty(),"preload resets all registry state");
        check(cleanupRegistry("RegistryPreLoad")==0 && f.api.removes==2,"empty preload no-op");
        bool zeroLog=false;
        for(const auto& line:logs)if(line.find("RegistryPreLoad")!=std::string::npos && line.find("removed=0 unresolved=0")!=std::string::npos)zeroLog=true;
        check(zeroLog,"empty preload still logs one count record");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a});ignoreRegistered(nullptr,true);
        releaseRegistered(nullptr,&f.player,10,true);
        check(cleanupRegistry("RegistryPreLoad")==1 && f.api.removes==1 && f.api.ignored.empty(),"released list cleaned once");
        revertRegistry(nullptr);
        check(f.api.removes==1,"preload then revert removes once");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a});ignoreRegistered(nullptr,true);
        releaseRegistered(nullptr,&f.player,10,true);
        registerTargets(nullptr,{&f.a,&f.b});ignoreRegistered(nullptr,true);
        check(registered.active.size()==2 && registered.last.size()==1 && planckApplied.size()==2,"ledger dedup across active/last");
        check(cleanupRegistry("RegistryPreLoad")==2 && f.api.removes==2,"same actor in both sets removed once");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a});ignoreRegistered(nullptr,true);
        revertRegistry(nullptr);
        check(f.api.removes==1 && f.api.ignored.empty(),"revert-first removes before handles are dropped");
        check(cleanupRegistry("RegistryNewGame")==0 && f.api.removes==1,"revert-first then new game removes once");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a,&f.b});ignoreRegistered(nullptr,true);
        RE::actors.erase(f.a.form); // Handle no longer resolves; never fabricate a raw pointer.
        revertRegistry(nullptr);
        check(f.api.removes==1 && f.api.ignored.contains(&f.a) && !f.api.ignored.contains(&f.b),"unresolved handle skipped, resolvable exclusion removed");
        check(planckApplied.empty() && registered.active.empty(),"unresolved handle consumed without replay");
        bool unresolvedLog=false;
        for(const auto& line:logs)if(line.find("RegistryRevert")!=std::string::npos && line.find("removed=1 unresolved=1")!=std::string::npos)unresolvedLog=true;
        check(unresolvedLog,"unresolved removal count explicitly logged");
        check(cleanupRegistry("RegistryNewGame")==0 && f.api.removes==1,"unresolved handle not retried after revert");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a});ignoreRegistered(nullptr,true);planck.store(nullptr);
        check(cleanupRegistry("RegistryPreLoad")==-1,"absent PLANCK transition returns -1");
        check(registered.active.empty() && registered.last.empty() && planckApplied.empty(),"absent PLANCK still resets");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a});ignoreRegistered(nullptr,true);
        registerTargets(nullptr,{&f.b});ignoreRegistered(nullptr,true);
        check(cleanupRegistry("RegistryNewGame")==2 && f.api.ignored.empty(),"replacement cannot lose applied exclusion bookkeeping");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a});ignoreRegistered(nullptr,true);ignoreRegistered(nullptr,false);
        check(cleanupRegistry("RegistryPreLoad")==0 && f.api.removes==1,"normal un-ignore removes lifecycle ledger entry");
    }
    {
        Fixture f;registerTargets(nullptr,{&f.a,&f.b});ignoreRegistered(nullptr,true);
        std::thread pre([]{cleanupRegistry("RegistryPreLoad");});
        std::thread rev([]{revertRegistry(nullptr);});
        std::thread game([]{cleanupRegistry("RegistryNewGame");});
        pre.join();rev.join();game.join();
        check(f.api.removes==2 && f.api.ignored.empty(),"competing lifecycle callbacks remove each applied actor once");
    }
    {
        Fixture f;f.api.ignored.insert(&f.b);f.api.throwBeforeAdd=2;
        registerTargets(nullptr,{&f.a,&f.b});
        check(ignoreRegistered(nullptr,true)==1 && planckApplied.size()==1,"ledger retains successful exclusion prefix after API exception");
        check(cleanupRegistry("RegistryPreLoad")==1 && f.api.removes==1,"only actually applied prefix removed");
        check(f.api.ignored.contains(&f.b) && !f.api.ignored.contains(&f.a),"unapplied target exclusion left alone");
    }
}
int main(){
    try{actualCallbacks();absentCancelAndReset();actualConcurrency();deadActorsUntouched();transitionCleanup();}
    catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
    std::cout<<checks<<" actual v3 callback checks passed (mock engine, 41-thread bursts; no game)\n";
}
