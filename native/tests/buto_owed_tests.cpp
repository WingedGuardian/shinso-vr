// Mock setup copied from unchanged buto_tests.cpp; no engine invocation.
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
    bool loaded=true,dead=false,deleted=false,combat=false,ai=false,pinned=true,essential=false;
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
    bool IsEssential()const{return essential;}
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
namespace {
#include "../src/buto_owed_runtime.hpp"
}
struct OwedFixture:Fixture {
    OwedFixture(){butoResetCharges();RE::ProcessLists::lists.highActorHandles={a.GetHandle()};}
    ~OwedFixture(){butoResetCharges();}
    std::vector<RE::Actor*> owed(float dps=450,float maximum=.5f,bool knock=false,int cap=6) {
        return butoPulseOwed(nullptr,&player,0,0,0,0,1,0,3200,600,dps,maximum,4.f,knock,&marks,cap);
    }
    void empty(bool legacy=false){
        if(legacy)butoPulse(nullptr,nullptr,0,0,0,0,1,0,0,600,0,4,false,nullptr,0);
        else butoPulseOwed(nullptr,nullptr,0,0,0,0,1,0,0,600,0,.5f,4,false,nullptr,0);
    }
};
void near(float actual,float expected,const char* why){check(std::abs(actual-expected)<.002f,why);}
void chargedIntervals(){
    OwedFixture f;
    check(f.owed()==std::vector<RE::Actor*>({&f.a}),"owed returns survivor");
    near(f.a.health,9955,"first call default .1 seconds");
    check(butoContacts.size()==1 && butoCharges.size()==1,"shared contact plus owned clock");
    f.at(.1);f.owed();near(f.a.health,9910,"normal 10 Hz damage");
    f.at(.47);f.owed();near(f.a.health,9743.5f,"stalled .37 second interval recovered");
    f.at(2);f.owed();near(f.a.health,9518.5f,"long stall capped .5 seconds");
    check(logs.back().find("charge_sec=0.5")!=std::string::npos,"log capped charge");
    check(logs.back().find("lane_age=2")!=std::string::npos,"log lane age");
    check(logs.back().find("damage=225")!=std::string::npos && logs.back().find("applied_damage=225")!=std::string::npos,"log effective and applied damage");
    f.at(2);f.owed();near(f.a.health,9518.5f,"same timestamp cannot replay credit");
    f.at(1.9);f.owed();near(f.a.health,9518.5f,"backwards clock no negative damage");
    check(logs.back().find("charge_sec=0")!=std::string::npos,"backwards clock logged zero");
}
void firstContactAndReentry(){
    OwedFixture f;f.a.position.y=-1;f.owed();
    check(f.a.damages==0 && butoContacts.empty(),"empty occupancy still records pulse clock");
    f.at(.28);f.a.position.y=30;f.owed();near(f.a.health,9874,"new actor uses preceding pulse .28");
    f.at(.38);f.a.position.y=-1;f.owed();
    check(butoContacts.empty() && butoCharges.empty(),"leaving erases both states");
    f.at(.48);f.a.position.y=30;f.owed();near(f.a.health,9829,"reentry uses latest pulse not old actor clock");
    near(static_cast<float>(butoContacts.front().state.firstInLane),1.48f,"reentry also resets reaction grace");
    f.at(.58);RE::ProcessLists::lists.highActorHandles.clear();f.owed();
    check(butoContacts.empty() && butoCharges.empty(),"discovery removal clears owed state");
    f.at(3);RE::ProcessLists::lists.highActorHandles={f.a.GetHandle()};f.owed();near(f.a.health,9604,"first-contact prior gap capped");
}
void independentTargets(){
    OwedFixture f;f.owed();f.at(.25);RE::ProcessLists::lists.highActorHandles.push_back(f.b.GetHandle());
    auto hit=f.owed(450,.5f,false,1);
    near(f.a.health,9842.5f,"continuing actor charged .25");near(f.b.health,9887.5f,"entrant charged prior call .25");
    check(hit==std::vector<RE::Actor*>({&f.b}),"blood cap preserves nearest dispatch");
    check(butoContacts.size()==2 && butoCharges.size()==2,"independent actor clocks");
    f.at(.35);f.b.position.y=-1;f.owed();f.at(.8);f.b.position.y=10;f.owed();
    near(f.a.health,9595,"continuous lane owed .9 total including first .1");
    near(f.b.health,9685,"reentrant uses .45 prior pulse");
    check(f.marks.adds==2,"marking remains deduplicated");
    check(f.api.adds==0 && f.api.removes==0,"no PLANCK side effects");
}
void chargedBlockingAndLethal(){
    {
        OwedFixture f;f.a.maximumHealth=600;f.a.blocking=true;
        f.owed();near(f.a.health,9977.5f,"blocking halves first charged damage");near(f.a.stamina,977.5f,"blocking drains prevented damage");
        f.at(.4);f.owed();near(f.a.health,9887.5f,"blocking halves .4 charge");near(f.a.stamina,887.5f,"charged blocking stamina drain");
        check(logs.back().find("damage=90")!=std::string::npos,"log post-block damage");
        f.a.blocking=false;f.at(.5);f.owed(450,.5f,true);
        near(f.a.health,9842.5f,"guard break unhalved charged damage");check(f.a.pushes==1,"Fighter guard break still knocks");
    }
    {
        OwedFixture f;f.a.health=100;f.a.position.y=-1;f.owed();f.a.position.y=30;f.at(.3);
        auto got=f.owed();check(got.empty(),"charged 135 exceeds lethal threshold");
        near(f.a.health,100,"lethal damage left to Papyrus");check(f.a.damages==0 && f.a.alarms==0 && f.a.pushes==0,"lethal combat untouched");
        check(butoLethal.size()==1 && butoCharges.size()==1,"lethal queued and credit committed");
        check(logs.back().find("damage=135")!=std::string::npos && logs.back().find("applied_damage=0")!=std::string::npos,"deferred lethal accounting explicit");
        f.at(.6);f.owed();check(butoLethal.size()==1,"lethal queue deduplicates");
        check(butoTakeLethal(nullptr)==std::vector<RE::Actor*>({&f.a}),"Papyrus lethal drain unchanged");
    }
    {
        OwedFixture f;f.a.maximumHealth=600;f.a.health=80;f.a.blocking=true;f.a.position.y=-1;f.owed();
        f.at(.3);f.a.position.y=30;f.owed();near(f.a.health,12.5f,"lethal uses halved 67.5 not raw135");check(butoLethal.empty(),"blocked survivor stays out of lethal queue");
    }
    {
        OwedFixture f;f.a.health=45;f.owed();check(butoLethal.size()==1 && f.a.damages==0,"exact charged threshold deferred");
    }
}
void essentialDamage(){
    {OwedFixture f;f.a.essential=true;f.a.health=45;f.owed();
     near(f.a.health,0,"essential exact threshold takes charged damage");
     check(f.a.damages==1 && butoLethal.empty() && butoLethalDamage.empty(),"essential never enters corpse handoff");
     check(f.a.essential && !f.a.dead,"essential policy retained; mock does not simulate bleedout");
     check(logs.back().find("essential=true:health_before=45:health_readback=true:health_after=0")!=std::string::npos,"actual health readback distinct from dispatched amount");
     f.at(0);f.owed();near(f.a.health,0,"same timestamp does not replay essential charge");}
    {OwedFixture f;f.a.essential=true;f.a.maximumHealth=600;f.a.health=20;f.a.blocking=true;f.owed();
     near(f.a.health,-2.5f,"essential blocking halves lethal charge");near(f.a.stamina,977.5f,"essential blocking drains prevented damage");
     check(butoLethal.empty() && f.a.damages==1,"health and stamina applied without corpse queue");}
    {OwedFixture f;f.a.essential=true;f.a.health=100;f.owed();f.at(1);f.owed();
     near(f.a.health,-170,"essential stalled charge uses existing half-second cap");
     check(butoLethal.empty() && butoCharges.size()==1,"essential uses shared owned interval state");}
}
void resetsAndMixing(){
    for(bool legacy:{false,true}){
        OwedFixture f;f.a.maximumHealth=600;f.a.yaw=3.14159265f;
        f.owed();check(butoContacts.front().state.blockStarted,"owned block cue established");
        f.empty(legacy);check(butoContacts.empty() && butoCharges.empty() && !butoHasLastPulse,"either API cancellation clears clock");
        check(f.a.animations.back()=="blockStop","owned cue cleanup preserved");
        f.at(10);f.owed();near(f.a.health,9910,"new barrage after cancel starts .1");
    }
    for(const char* why:{"ButoWorldReset","ButoRevert"}){
        OwedFixture f;f.owed();butoLethal.push_back(f.b.GetHandle());clearButo(why);
        check(butoContacts.empty() && butoCharges.empty() && butoLethal.empty() && !butoHasLastPulse,"load/revert common cleanup clears all clocks");
        clearButo(why);check(butoCharges.empty(),"cleanup idempotent");f.at(20);f.owed();near(f.a.health,9910,"post-world-reset first charge");
    }
    {
        OwedFixture f;f.owed();f.at(.3);f.pulse(135,false);
        check(butoCharges.empty(),"legacy pulse invalidates prior owed credit");
        f.at(.4);f.owed();near(f.a.health,9775,"mixed API interval not charged twice");
        check(butoContacts.size()==1,"reaction contact shared across APIs");
    }
    {
        OwedFixture f;f.pulse(45,false);f.at(.25);f.owed();near(f.a.health,9842.5f,"first owed after legacy uses shared clock");
    }
}
void validationAndExceptions(){
    {
        OwedFixture f;const float nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
        for(const auto args:std::vector<std::pair<float,float>>{{-1.f,.5f},{nan,.5f},{inf,.5f},{450.f,-1.f},{450.f,nan},{450.f,inf},{std::numeric_limits<float>::max(),2.f}}){
            const auto n=logs.size();check(f.owed(args.first,args.second).empty(),"invalid owed inputs rejected");
            check(f.a.damages==0 && !butoHasLastPulse,"invalid call changes neither damage nor clock");
            check(logs.size()==n+1 && logs.back().find("invalidParameters")!=std::string::npos,"one buffered invalid-call log");
        }
        f.owed(450,0);near(f.a.health,10000,"zero cap zero damage");
    }
    {
        OwedFixture f;f.owed(450,.02f);near(f.a.health,9991,"default first charge respects smaller cap");
        f.at(.2);f.owed(0,.5f);near(f.a.health,9991,"zero DPS consumes time without damage");
        f.at(.3);f.owed();near(f.a.health,9946,"zero DPS interval never repaid later");
    }
    {
        OwedFixture f;RE::throwDamageAt=1;f.owed();check(logs.back().find("exception_no_replay")!=std::string::npos,"damage exception contained");
        check(butoCharges.size()==1,"uncertain dispatch consumes credit");RE::throwDamageAt=0;f.at(.1);f.owed();near(f.a.health,9955,"exception interval not replayed");
    }
    {
        OwedFixture f;f.owed();f.at(.1);f.a.loaded=false;f.owed();check(butoCharges.empty(),"unloaded removes clock");
        f.a.loaded=true;f.at(.2);f.owed();near(f.a.health,9910,"reloaded target first contact interval");
    }
    {
        OwedFixture f;const auto n=logs.size();f.owed();check(logs.size()==n+1,"one buffered successful-call log");
        check(logs.back().find("ProcessButoPulseOwed")!=std::string::npos && logs.back().find("qpc_hz=1000000")!=std::string::npos,"new operation and QPC diagnostics");
    }
}
void cadenceAccounting(){
    OwedFixture f;double total=.1,prior=0;
    for(double t:{0.,.1,.23,.63,.73,1.4,1.5}){
        if(t>0)total+=std::min(t-prior,.5);f.at(t);f.owed();prior=t;
    }
    near(10000-f.a.health,static_cast<float>(450*total),"delivered sum equals capped owed intervals");
    check(f.a.damages==7,"one damage dispatch per observed pulse");
}
int main(){try{
    chargedIntervals();firstContactAndReentry();independentTargets();chargedBlockingAndLethal();essentialDamage();resetsAndMixing();validationAndExceptions();cadenceAccounting();
    std::cout<<checks<<" owed-time production-callback checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
