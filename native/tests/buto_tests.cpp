// Compile the actual v4 Buto callback implementation against an explicit fake engine.
// This checks native control flow, not SKSE ABI, engine scheduling or VR physics.
#include "../src/batch.hpp"
#include "../src/registry.hpp"
#include "../src/buto_core.hpp"
#include "../src/buto_policy.hpp"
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
enum class ActorValue { kHealth,kStamina };
struct BGSKeyword {};
struct TESForm {template<class T> static T* LookupByID(std::uint32_t){static T value;return &value;}};
struct TESRace {std::uint32_t form=0;bool dragon=false;std::uint32_t GetFormID()const{return form;}bool HasKeyword(BGSKeyword*)const{return dragon;}};
enum class KNOCK_STATE_ENUM { kNormal,kGetUp,kDown,kQueued };
struct BSFixedString {const char* value;};
enum class PROCESS_TYPE {kHigh,kMiddleHigh,kNone};
struct Actor;
std::vector<std::string> events;
float lastForce=0;NiPoint3 lastOrigin;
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
    int wakes=0,unpins=0,pushes=0,alarms=0,combats=0,damages=0;
    float health=10000,maximumHealth=300,stamina=1000,yaw=0;bool teammate=false,blocking=false;
    unsigned level=20;int blockingReads=0;TESRace race;KNOCK_STATE_ENUM posture=KNOCK_STATE_ENUM::kNormal;
    bool animationAccepts=true,throwAnimation=false;std::vector<std::string> animations;std::map<std::string,float> variables;
    float GetActorValue(ActorValue av)const{if(av==ActorValue::kHealth){events.push_back("health:"+std::to_string(form));return health;}return stamina;}
    float GetActorValueMax(ActorValue)const{return maximumHealth;}
    unsigned GetLevel()const{return level;}TESRace* GetRace(){return &race;}
    KNOCK_STATE_ENUM GetKnockState()const{return posture;}
    float GetAngleZ()const{return yaw;}
    bool IsBlocking(){if(!runtime.currentProcess)throw std::runtime_error("null-process blocking read");++blockingReads;return blocking;}
    bool NotifyAnimationGraph(BSFixedString event){if(throwAnimation)throw std::runtime_error("animation fixture");animations.push_back(event.value);return animationAccepts;}
    bool SetGraphVariableFloat(BSFixedString name,float value){variables[name.value]=value;return animationAccepts;}
    AIProcess process;
    struct Runtime { AIProcess* currentProcess=nullptr; } runtime{&process};
    ActorHandle GetHandle()const{return {form};}
    std::uint32_t GetFormID()const{return form;}
    bool IsDeleted()const{return deleted;} bool IsDead()const{return dead;}
    bool Is3DLoaded()const{return loaded;} bool IsInCombat()const{return combat;}
    PROCESS_TYPE GetProcessLevel()const{return runtime.currentProcess?runtime.currentProcess->level:PROCESS_TYPE::kNone;}
    Runtime& GetActorRuntimeData(){return runtime;}
    void EnableAI(bool v){ai=v;++wakes;}
    bool StartCombat(Actor*){events.push_back("combat:"+std::to_string(form));combat=true;++combats;return true;}
};
struct BGSListForm {
    std::set<Actor*> values;int adds=0;
    bool HasForm(Actor* a)const{return values.contains(a);}
    void AddForm(Actor* a){events.push_back("mark:"+std::to_string(a->form));values.insert(a);++adds;}
};
std::vector<std::uint32_t> pushOrder;
int damageAttempts=0,throwDamageAt=0;
void AIProcess::KnockExplosion(Actor* a,const NiPoint3& origin,float force){lastForce=force;lastOrigin=origin;events.push_back("push:"+std::to_string(a->form));++a->pushes;pushOrder.push_back(a->form);}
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
    void operator()(void* vm,std::uint32_t stack,RE::Actor* actor,const RE::BSFixedString* av,float amount)const {
        if(value!=0x9848B0 || vm || stack || (std::string(av->value)!="Health" && std::string(av->value)!="Stamina"))
            throw std::runtime_error("incorrect damage wrapper binding");
        if(std::string(av->value)=="Stamina"){actor->stamina-=amount;RE::events.push_back("stamina:"+std::to_string(actor->form));return;}
        if(++RE::damageAttempts==RE::throwDamageAt)throw std::runtime_error("damage fixture");
        actor->health-=amount;++actor->damages;
        RE::events.push_back("damage:"+std::to_string(actor->form));
    }
    void operator()(void*,std::uint32_t,RE::Actor* actor)const {
        if(value!=0x986530)throw std::runtime_error("incorrect alarm binding");
        RE::events.push_back("alarm:"+std::to_string(actor->form));++actor->alarms;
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
#include "../src/buto_runtime.hpp"
}
int checks=0;
void check(bool ok,const char* reason){++checks;if(!ok)throw std::runtime_error(reason);}
struct Fixture {
    RE::PlayerCharacter player;
    RE::Actor a,b,c,other;
    RE::BGSListForm marks;
    PlanckInterface api;
    Fixture() {
        registered.clear();planckApplied.clear();butoLethal.clear();butoContacts.clear();
        RE::actors.clear();RE::pushOrder.clear();RE::events.clear();RE::ProcessLists::lists={};
        RE::damageAttempts=0;RE::throwDamageAt=0;
        player.form=0x14;a.form=0x100;b.form=0x101;c.form=0x102;other.form=0x103;
        RE::PlayerCharacter::player=&player;
        RE::actors={{player.form,&player},{a.form,&a},{b.form,&b},{c.form,&c},{other.form,&other}};
        a.position.y=30;b.position.y=10;c.position.y=20;other.position.y=100;
        RE::ProcessLists::lists.highActorHandles={a.GetHandle(),b.GetHandle(),c.GetHandle()};
        planck.store(&api);ticks.store(1000000);logs.clear();
    }
    ~Fixture(){registered.clear();planckApplied.clear();butoLethal.clear();butoContacts.clear();planck.store(nullptr);RE::actors.clear();}
    void at(double elapsed){ticks.store(1000000+static_cast<std::int64_t>(elapsed*1000000.0));}
    std::vector<RE::Actor*> pulse(float damage=45,bool knock=true,int cap=6) {
        return butoPulse(nullptr,&player,0,0,0,0,1,0,3200,600,damage,4.f,knock,&marks,cap);
    }
};
void boundaries() {
    Fixture f;RE::ProcessLists::lists.highActorHandles={f.a.GetHandle()};
    for(const auto& position:std::vector<RE::NiPoint3>{{0,0,0},{0,-1,0},{0,3200,0},{600,100,0},
             {600.1f,100,0},{0,3200.1f,0},{0,100,600},{0,100,600.1f}}) {
        f.a.position=position;
        const bool inside=position.y>0 && position.y<=3200 && position.x<=600 && position.z<=600;
        const int before=f.a.damages;
        auto hit=f.pulse(5,false);
        check(hit.size()==(inside?1U:0U),"lane strict origin/inclusive forward/radial boundaries");
        check(f.a.damages-before==(inside?1:0),"boundary damage exactly once");
    }
    f.a.position={0,80,60};
    auto tilted=butoPulse(nullptr,&f.player,0,0,0,0,.8f,.6f,100,1,5,1.5f,false,&f.marks,6);
    check(tilted.size()==1,"pitched lane including range endpoint");
    f.a.position={0,80,62};
    check(butoPulse(nullptr,&f.player,0,0,0,0,.8f,.6f,100,1,5,1.5f,false,&f.marks,6).empty(),"pitched outside radial boundary");
    check(logs.back().find("fwd=")!=std::string::npos && logs.back().find("perp=")!=std::string::npos,"geometry diagnostics");
}
void filteringAndDiscovery() {
    Fixture f;auto& lists=RE::ProcessLists::lists;
    f.a.dead=true;f.b.loaded=false;f.c.teammate=true;
    lists.highActorHandles={f.player.GetHandle(),{},f.a.GetHandle(),f.b.GetHandle(),f.c.GetHandle()};
    lists.middleHighActorHandles={f.c.GetHandle()};
    auto got=f.pulse();
    check(got==std::vector<RE::Actor*>({&f.c}),"caster/None/dead/unloaded/dup skipped, teammate included");
    check(f.a.damages==0 && f.a.pushes==0 && f.a.alarms==0 && f.a.wakes==0,"corpse untouched");
    check(f.b.damages==0 && f.marks.adds==1,"unloaded actor not marked or damaged");
    check(f.c.damages==1,"duplicate across process lists not damaged twice");
    f.c.position.y=-1;f.a.dead=false;f.a.position.y=15;lists.highActorHandles={f.a.GetHandle()};
    check(f.pulse(5,false)==std::vector<RE::Actor*>({&f.a}),"fresh list discovers entrant");
    lists.highActorHandles={f.c.GetHandle()};
    check(f.pulse(5,false).empty() && f.c.damages==1,"leaving lane receives no next-pulse damage");
    f.player.position.y=10;lists.highActorHandles={f.player.GetHandle(),f.a.GetHandle(),f.other.GetHandle()};
    auto npc=butoPulse(nullptr,&f.other,0,0,0,0,1,0,3200,600,5,1.5f,false,nullptr,6);
    check(npc==std::vector<RE::Actor*>({&f.a}),"player excluded independently of NPC caster");
}
void orderCapAndDamage() {
    Fixture f;
    const auto got=f.pulse(67.5f,true,2);
    check(got==std::vector<RE::Actor*>({&f.b,&f.c}),"nearest fwd order and cap");
    check(RE::pushOrder==std::vector<std::uint32_t>({f.b.form,f.c.form,f.a.form}),"push dispatch nearest first");
    for(auto* a:{&f.a,&f.b,&f.c}) {
        check(a->health==9932.5f && a->damages==1,"exact caller-supplied damage");
        check(a->alarms==1 && a->combats==1 && a->pushes==1,"aggro then survivor shove");
        check(a->wakes==0 && a->unpins==0,"Buto never uses Bankai wake/unpin");
    }
    check(f.marks.adds==3,"marks first pulse");
    f.pulse(45,false,0);
    check(f.marks.adds==3,"Korose marking dedup across pulses");
    check(f.a.alarms==1 && f.a.combats==1,"already in combat no alarm");
    check(f.a.pushes==1 && f.a.damages==2,"damage on non-knock pulse");
    check(f.pulse(0,false,-1).empty(),"negative blood cap clamped zero without cancelling combat");
    f.b.process.level=RE::PROCESS_TYPE::kMiddleHigh;
    f.c.runtime.currentProcess=nullptr;RE::pushOrder.clear();
    f.pulse(1,true);
    check(RE::pushOrder==std::vector<std::uint32_t>({f.a.form}),"knock only High with process");
    check(f.b.damages==4 && f.c.damages==4,"middleHigh/no-process still take damage");
    check(f.api.adds==0 && f.api.removes==0,"no PLANCK exclusion side effects");
}
void lethalContract() {
    Fixture f;f.a.health=45;f.b.health=20;f.c.health=1000;
    auto got=f.pulse(45,true);
    check(got==std::vector<RE::Actor*>({&f.c}),"blood survivors exclude lethal targets");
    for(auto* a:{&f.a,&f.b})check(a->damages==0 && a->alarms==0 && a->pushes==0 && a->health<=45,"lethal no combat side effects");
    check(f.marks.adds==3,"lethal still receives spec's Korose mark");
    f.pulse(45,true);
    check(butoLethal.size()==2,"lethal dedup across pulses before take");
    const auto taken=butoTakeLethal(nullptr);
    check(taken==std::vector<RE::Actor*>({&f.b,&f.a}),"nearest-first lethal discovery order");
    check(butoLethal.empty() && butoTakeLethal(nullptr).empty(),"Take clears and returns each once");
    check(f.a.health==45 && f.b.health==20,"Take never performs death sequence");
    f.pulse(45,false);f.a.loaded=false;RE::actors.erase(f.b.form);
    check(butoTakeLethal(nullptr).empty() && butoLethal.empty(),"unloaded/unresolvable lethal skipped and consumed safely");
    RE::actors[f.b.form]=&f.b;f.a.loaded=true;f.pulse(45,false);f.a.dead=true;f.b.dead=true;
    check(butoTakeLethal(nullptr).empty(),"externally dead lethal never returned for Papyrus death sequence");
    f.a.dead=false;f.b.dead=false;f.pulse(45,false);clearButo("ButoRevert");
    check(butoLethal.empty(),"revert/load reset clears Buto queue");
}
void invalidAndExceptions() {
    Fixture f;
    check(butoPulse(nullptr,nullptr,0,0,0,0,1,0,3200,600,45,1.5f,true,&f.marks,6).empty(),"None caster rejected");
    check(butoPulse(nullptr,&f.player,0,0,0,0,0,0,3200,600,45,1.5f,true,&f.marks,6).empty(),"zero aim rejected");
    check(butoPulse(nullptr,&f.player,0,0,0,0,1,0,-1,600,45,1.5f,true,&f.marks,6).empty(),"negative range rejected");
    check(f.pulse(-1).empty(),"negative damage rejected");
    check(f.pulse(std::numeric_limits<float>::quiet_NaN()).empty(),"NaN damage rejected");
    check(f.a.damages==0 && f.marks.adds==0,"invalid calls have no effects");
    RE::throwDamageAt=2;
    const auto partial=f.pulse(45,false);
    check(partial==std::vector<RE::Actor*>({&f.b}) && f.b.damages==1 && f.c.damages==0 && f.a.damages==0,"damage exception returns prefix without replay");
    check(logs.back().find("exception_no_replay")!=std::string::npos,"exception diagnostic");
    RE::throwDamageAt=0;
    const auto before=logs.size();f.pulse(1,false);
    check(logs.size()==before+1,"one pulse log after processing");
    const auto takeBefore=logs.size();butoTakeLethal(nullptr);
    check(logs.size()==takeBefore+1,"one take log including empty list");
    RE::TaskQueueInterface::fail=true;
    f.pulse(1,false);RE::TaskQueueInterface::fail=false;
    check(logs.back().find("queue_probe_failed")!=std::string::npos,"queue diagnostic exception contained");
}
void stateIsolationAndConcurrentTake() {
    Fixture f;
    registerTargets(nullptr,{&f.other});ignoreRegistered(nullptr,true);
    f.a.health=1;f.b.health=1;f.c.health=1;f.pulse();
    check(registered.active.size()==1 && f.api.adds==1 && f.api.removes==0,"Buto leaves Bankai registry/exclusions intact");
    std::vector<RE::Actor*> a,b;
    std::thread first([&]{a=butoTakeLethal(nullptr);});
    std::thread second([&]{b=butoTakeLethal(nullptr);});first.join();second.join();
    check(a.size()+b.size()==3 && (a.empty() || b.empty()),"concurrent takes consume lethal queue once");
    check(registered.active.size()==1,"taking lethals leaves Bankai registry intact");
}
void pipelineAndDrain() {
    Fixture f;RE::ProcessLists::lists.highActorHandles={f.b.GetHandle()};
    f.pulse(45,true);
    const auto id=std::to_string(f.b.form);
    check(RE::events==std::vector<std::string>({"mark:"+id,"health:"+id,"damage:"+id,"alarm:"+id,"combat:"+id,"push:"+id}),"mark-health-damage-alarm-combat-knock dispatch order");
    f.b.health=45;f.b.combat=false;RE::events.clear();f.pulse(45,true);
    check(RE::events==std::vector<std::string>({"health:"+id}),"already marked lethal performs health read only");
    RE::events.clear();butoTakeLethal(nullptr);
    check(RE::events.empty(),"cancellation drain returns handles without touching engine combat state");
    check(butoTakeLethal(nullptr).empty(),"drained prior cast has no stale lethal handoff");
    f.a.position.y=f.c.position.y=10;f.b.health=1000;
    RE::ProcessLists::lists.highActorHandles={f.c.GetHandle(),f.a.GetHandle(),f.b.GetHandle()};
    check(f.pulse(1,false)==std::vector<RE::Actor*>({&f.c,&f.a,&f.b}),"equal-forward targets preserve discovery order");
    f.a.deleted=true;f.c.health=std::numeric_limits<float>::infinity();
    RE::ProcessLists::lists.highActorHandles={f.a.GetHandle(),f.c.GetHandle()};
    check(f.pulse(1,false).empty() && f.a.damages==1 && f.c.damages==1,"deleted/invalid-health targets do not receive damage");
}
void largeLethalQueue() {
    Fixture f;std::vector<RE::Actor> crowd(160);
    auto& handles=RE::ProcessLists::lists.highActorHandles;handles.clear();
    for(std::size_t i=0;i<crowd.size();++i) {
        auto& a=crowd[i];a.form=0x200+static_cast<std::uint32_t>(i);a.health=1;a.position.y=static_cast<float>(i+1);
        RE::actors[a.form]=&a;handles.push_back(a.GetHandle());
    }
    check(f.pulse(45,false).empty() && butoLethal.size()==crowd.size(),"lethal queue is not truncated at a blood/128 target cap");
    auto take=butoTakeLethal(nullptr);
    check(take.size()==crowd.size() && take.front()==&crowd.front() && take.back()==&crowd.back(),"native Take returns every queued lethal in discovery order");
    check(butoTakeLethal(nullptr).empty(),"large native queue consumed once; VM array transport remains runtime qualification");
}
void nativeKnockRules() {
    Fixture f;auto& a=f.a;RE::ProcessLists::lists.highActorHandles={a.GetHandle()};
    a.maximumHealth=399;a.level=29;a.posture=RE::KNOCK_STATE_ENUM::kGetUp;a.blocking=true;
    f.at(0);f.pulse();f.at(.1);f.pulse();
    check(a.pushes==2 && a.health==9910 && a.stamina==1000,"actual Fodder reknocks get-up and ignores block");
    check(RE::lastForce==4 && RE::lastOrigin.y==f.player.position.y,"caller force4 and caster origin reach engine adapter unchanged");
    clearButo("test-reset");a.pushes=0;a.blocking=false;a.maximumHealth=400;a.posture=RE::KNOCK_STATE_ENUM::kNormal;
    f.at(1);f.pulse();a.posture=RE::KNOCK_STATE_ENUM::kDown;f.at(1.1);f.pulse();
    a.posture=RE::KNOCK_STATE_ENUM::kGetUp;f.at(2);f.pulse();check(a.pushes==1,"Fighter does not knock while getting up");
    a.posture=RE::KNOCK_STATE_ENUM::kNormal;f.at(3);f.pulse();f.at(3.499);f.pulse();
    check(a.pushes==1,"actual Fighter standing gate waits .5");f.at(3.5);f.pulse();check(a.pushes==2,"actual Fighter standing gate opens at .5");
    clearButo("test-reset");a.pushes=0;a.maximumHealth=1200;
    f.at(4);f.pulse();check(a.animations.back()=="staggerStart" && a.variables["staggerMagnitude"]==1,"actual Elite first contact heavy stagger");
    f.at(5.499);f.pulse();check(a.pushes==0,"actual Elite entry grace1.5");
    f.at(5.5);f.pulse();check(a.pushes==1,"actual Elite grace boundary");
    a.posture=RE::KNOCK_STATE_ENUM::kDown;f.at(6);f.pulse();
    a.posture=RE::KNOCK_STATE_ENUM::kNormal;f.at(7);f.pulse();f.at(8.499);f.pulse();
    check(a.pushes==1,"actual Elite standing gate under1.5");f.at(8.5);f.pulse();check(a.pushes==2,"actual Elite standing gate1.5");
    clearButo("test-reset");a.maximumHealth=399;a.race.form=0x131F9;a.pushes=0;
    f.at(9);f.pulse();check(a.pushes==0 && butoContacts.front().state.firstInLane==10,"giant follows Elite grace with low stats");
    a.race.form=0x131F1;check(butoTier(&a,399)==buto::Tier::elite,"native exact Centurion race override");
    a.race.form=0x131F2;check(butoTier(&a,399)==buto::Tier::fodder,"Dwarven sphere not accidentally overridden");
    a.race.dragon=true;check(butoTier(&a,399)==buto::Tier::unbreakable,"native dragon keyword override");
    a.race.dragon=false;a.race.form=0;a.level=100;
    check(butoTier(&a,399)==buto::Tier::unbreakable,"actual level100 outranks low maxHP");
}
void nativeGuardRules() {
    Fixture f;auto& a=f.a;RE::ProcessLists::lists.highActorHandles={a.GetHandle()};
    a.maximumHealth=400;a.blocking=true;a.stamina=10;
    f.at(0);f.pulse(45);
    check(a.health==9977.5f && a.stamina==-12.5f && a.pushes==0,"actual blocking half damage and exact prevented stamina drain");
    f.at(.1);f.pulse(45);
    check(a.health==9932.5f && a.pushes==1,"guard exhaustion knocks next pulse with full damage");
    clearButo("test-reset");a.stamina=100;a.health=30;a.pushes=0;
    f.at(1);auto blood=f.pulse(45);
    check(blood.size()==1 && a.health==7.5f && butoLethal.empty(),"lethal threshold uses guarded damage, not supplied45");
    const auto before=a.health;f.at(1.1);f.pulse(45);
    check(a.health==before && butoTakeLethal(nullptr)==std::vector<RE::Actor*>({&a}),"guarded lethal marked only and returned once");
    a.health=10000;a.runtime.currentProcess=nullptr;const int reads=a.blockingReads;
    f.at(2);f.pulse(45);
    check(a.blockingReads==reads && a.health==9955,"no-process actor never calls IsBlocking, still gets unguarded damage");
    check(logs.back().find("block_checked=false")!=std::string::npos,"no-process safety decision logged");
    a.runtime.currentProcess=&a.process;a.maximumHealth=3000;a.blocking=false;a.animations.clear();
    clearButo("test-reset");f.at(3);f.pulse();
    check(a.pushes==0 && a.animations.back()=="staggerStart" && a.variables["staggerMagnitude"]==1,"Unbreakable large-band heavy stagger, no knockdown");
    auto n=a.animations.size();f.at(4.499);f.pulse();check(a.animations.size()==n,"actual heavy stagger cooldown");
    f.at(4.5);f.pulse();check(a.animations.size()==n+1 && a.variables["staggerMagnitude"]==.5f,"actual regular stagger at1.5s");
    a.blocking=true;f.at(6);f.pulse();check(a.animations.back()=="blockHitStart" && a.pushes==0,"Unbreakable actual shield-hit recoil event");
    a.blocking=false;f.at(6.1);f.pulse();check(a.variables["staggerMagnitude"]==1 && a.animations.back()=="staggerStart","Unbreakable guard drop gives heavy immediately next observed pulse");
    clearButo("test-reset");a.animationAccepts=false;a.animations.clear();f.at(7);f.pulse();
    check(!butoContacts.front().state.heavyStaggerDone,"rejected graph write never records a successful heavy");
    a.animationAccepts=true;f.at(7.1);f.pulse();check(butoContacts.front().state.heavyStaggerDone,"retry of previously rejected heavy is recorded only after dispatch");
}
void ownedCueCleanup() {
    Fixture f;auto& a=f.a;RE::ProcessLists::lists.highActorHandles={a.GetHandle()};
    a.maximumHealth=400;a.yaw=3.14159265f;
    f.at(0);f.pulse(1,false);
    check(a.animations==std::vector<std::string>({"blockStart"}) && butoContacts.front().state.blockStarted,"facing Fighter entry starts one owned block cue");
    a.blocking=true;f.at(.1);f.pulse(1,false);
    check(a.animations.size()==1 && logs.back().find("cue_observed=true:cue_blocking=true")!=std::string::npos,"cue not repeated and next-pulse actual blocking logged");
    a.position.y=-1;f.at(.2);f.pulse(1,false);
    check(a.animations.back()=="blockStop" && butoContacts.empty(),"lane exit stops owned cue and forgets contact");
    f.at(.3);f.pulse(1,false);check(a.animations.size()==2,"exit cleanup is idempotent");
    a.position.y=30;a.blocking=true;f.at(.4);f.pulse(1,false);
    a.position.y=-1;f.at(.5);f.pulse(1,false);
    check(a.animations.size()==2,"pre-existing guard receives neither start nor owned stop");
    a.position.y=30;a.blocking=false;f.at(.6);f.pulse(1,false);
    check(a.animations.back()=="blockStart","new entry cues once again");
    const auto n=a.animations.size();
    check(butoPulse(nullptr,nullptr,0,0,0,0,1,0,0,600,0,4,false,nullptr,0).empty(),"zero-range existing API cleanup does not need live caster");
    check(a.animations.size()==n+1 && a.animations.back()=="blockStop" && butoContacts.empty(),"barrage end clears owned block without new native");
    butoPulse(nullptr,nullptr,0,0,0,0,1,0,0,600,0,4,false,nullptr,0);
    check(a.animations.size()==n+1,"repeated cancellation has no duplicate stop");
    f.at(.7);f.pulse(1,false);const auto after=a.animations.size();clearButo("ButoWorldReset");clearButo("ButoRevert");
    check(a.animations.size()==after+1 && butoContacts.empty() && butoLethal.empty(),"world/reset then revert stop once and clear memory");
    f.at(.8);f.pulse(1,false);RE::actors.erase(a.form);clearButo("ButoRevert");
    check(butoContacts.empty() && logs.back().find("unresolved=1")!=std::string::npos,"unresolvable cue handle safely skipped and counted");
    RE::actors[a.form]=&a;a.animationAccepts=false;a.animations.clear();f.at(1);f.pulse(1,false);
    check(!butoContacts.front().state.blockStarted,"failed block-start event does not establish ownership");
    a.animationAccepts=true;a.position.y=-1;f.at(1.1);f.pulse(1,false);
    check(a.animations==std::vector<std::string>({"blockStart"}),"failed cue receives no block-stop on exit");
    a.position.y=30;a.yaw=0;a.animations.clear();f.at(1.2);f.pulse(1,false);
    check(a.animations.empty(),"back-turned entry does not force a guard cue");
    a.position.y=-1;f.at(1.3);f.pulse(1,false);a.position.y=30;a.yaw=3.14159265f;a.stamina=0;f.at(1.4);f.pulse(1,false);
    check(a.animations.empty(),"exhausted entry does not force a guard cue");
    butoLethal.push_back(f.b.GetHandle());const auto prior=logs.size();
    butoPulse(nullptr,nullptr,0,0,0,0,1,0,0,600,0,4,false,nullptr,0);
    check(butoLethal.size()==1 && logs.size()==prior+1,"final empty lane preserves lethal queue and writes one record");
    check(butoTakeLethal(nullptr)==std::vector<RE::Actor*>({&f.b}),"lethals are drained separately from contact cleanup");

}
void eliteGuardLadder() {
    Fixture f;auto& a=f.a;RE::ProcessLists::lists.highActorHandles={a.GetHandle()};a.maximumHealth=1200;a.blocking=true;
    f.at(0);f.pulse();check(a.animations.back()=="blockHitStart" && a.pushes==0,"actual Elite guarded entry recoils without knock");
    a.blocking=false;f.at(.1);f.pulse();check(a.animations.back()=="staggerStart" && a.variables["staggerMagnitude"]==1 && a.pushes==0,"actual Elite grace guard break heavy, never knock");
    a.blocking=true;f.at(1.4);f.pulse();a.blocking=false;f.at(1.5);f.pulse();
    check(a.pushes==1,"actual Elite after-grace guard break knocks");
}
void cleanupFailureContainment() {
    Fixture f;f.a.maximumHealth=f.b.maximumHealth=400;f.a.yaw=f.b.yaw=3.14159265f;
    RE::ProcessLists::lists.highActorHandles={f.a.GetHandle(),f.b.GetHandle()};f.at(0);f.pulse(1,false);
    butoLethal.push_back(f.c.GetHandle());f.a.throwAnimation=true;clearButo("ButoWorldReset");
    check(butoContacts.empty() && butoLethal.empty(),"world reset clears all state even if one owned block stop throws");
    check(f.b.animations.back()=="blockStop" && logs.back().find("cleanup_faults=1")!=std::string::npos,"cleanup continues to other actors and reports fault without VM throw");
}
int main() {
    try{boundaries();filteringAndDiscovery();orderCapAndDamage();lethalContract();invalidAndExceptions();stateIsolationAndConcurrentTake();pipelineAndDrain();largeLethalQueue();nativeKnockRules();nativeGuardRules();ownedCueCleanup();eliteGuardLadder();cleanupFailureContainment();}
    catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
    std::cout<<checks<<" actual Buto callback checks passed (mock engine; no game)\n";
}
