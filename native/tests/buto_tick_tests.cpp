// Compile the actual v4 Buto callback implementation against an explicit fake engine.
// This checks native control flow, not SKSE ABI, engine scheduling or VR physics.
#include "../src/batch.hpp"
#include "../src/registry.hpp"
#include "../src/buto_core.hpp"
#include "../src/buto_policy.hpp"
#include <fmt/format.h>
#include <functional>
#include <utility>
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
bool throwFinalLog=false;
namespace spdlog {
template<class... T> void info(fmt::format_string<T...> pattern,T&&... args) {
    if(throwFinalLog)throw std::runtime_error("log fixture");
    auto text=fmt::format(pattern,std::forward<T>(args)...);
    std::lock_guard lock(logMutex);logs.push_back(std::move(text));
}
}
namespace RE {
namespace BSScript {struct IVirtualMachine {}; }
using VMStackID=std::uint32_t;
struct BGSImpactDataSet {};struct TESSound {};struct BGSReferenceEffect {};
struct StaticFunctionTag {};
struct NiPoint3 { float x=0,y=0,z=0; };
template<class T> class NiPointer {
    T* p=nullptr;
public:
    NiPointer()=default; explicit NiPointer(T* v):p(v){if(p)++p->retained;}
    NiPointer(const NiPointer& v):NiPointer(v.p){}
    NiPointer(NiPointer&& v) noexcept:p(std::exchange(v.p,nullptr)){}
    NiPointer& operator=(NiPointer v) noexcept {std::swap(p,v.p);return *this;}
    ~NiPointer(){if(p)--p->retained;}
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
    int retained=0;
    virtual ~TESObjectREFR()=default;
    NiPoint3 position;
    NiPoint3 GetPosition()const{return position;}
    template<class T> T* As(){return dynamic_cast<T*>(this);}
};
struct AIProcess { PROCESS_TYPE level=PROCESS_TYPE::kHigh;void KnockExplosion(Actor*,const NiPoint3&,float); };
struct Actor:TESObjectREFR {
    std::uint32_t form=0;
    bool deferred=false;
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
namespace BSContainer {enum class ForEachResult {kContinue,kStop};}
struct TES {
    static inline std::vector<TESObjectREFR*> references;
    static inline bool enumerating=false,available=true;
    static TES* GetSingleton(){static TES instance;return available?&instance:nullptr;}
    void ForEachReference(std::function<BSContainer::ForEachResult(TESObjectREFR*)> cb) {
        enumerating=true;
        for(auto* ref:references)if(cb(ref)==BSContainer::ForEachResult::kStop)break;
        enumerating=false;
    }
};
struct TaskQueueInterface {
    static inline bool fail = false;
    static bool ShouldUseTaskQueue(){if(fail)throw std::runtime_error("queue fixture");return true;}
};
}
RE::BSScript::IVirtualMachine fixtureVM;
constexpr RE::VMStackID stackID=1234;
RE::BGSImpactDataSet fixtureImpact;
RE::TESSound fixtureSlash;
RE::BGSReferenceEffect fixtureSpray;
int randomCalls=0,impactCalls=0,soundCalls=0,sprayCalls=0,throwSoundAt=0;
bool impactResult=true,killOnImpact=false,unloadOnSound=false;
std::int32_t soundResult=17;
std::vector<std::string> impactNodes;
std::vector<float> durations;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
void context(RE::BSScript::IVirtualMachine* machine,RE::VMStackID stack){require(machine==&fixtureVM && stack==stackID,"real VM/stack must be forwarded unchanged");}
RE::Actor* actor(RE::TESObjectREFR* reference){require(!RE::TES::enumerating,"FX dispatched outside cell-list enumeration lock");auto* target=dynamic_cast<RE::Actor*>(reference);require(target && target->retained>0,"actor lifetime must be retained across engine calls");return target;}
std::vector<std::string>& events=RE::events;
std::function<void()> onImpact;
std::string deathThrowStep;
std::uint32_t deathThrowActor=0;
bool confirmDeath=true,unloadAfterStart=false;
int startCalls=0,endCalls=0,ragdollCalls=0,nativeDamages=0,detectCalls=0;
float lastNativeDamage=0;
void deathFault(const char* step,RE::Actor* a){if(deathThrowStep==step && (!deathThrowActor || deathThrowActor==a->form))throw std::runtime_error("death stage fixture");}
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
        if(vm){context(static_cast<RE::BSScript::IVirtualMachine*>(vm),stack);++nativeDamages;lastNativeDamage=amount;RE::events.push_back("native_damage:"+std::to_string(actor->form));deathFault("damage",actor);}
        if(value!=0x9848B0 || (!vm && stack) || (std::string(av->value)!="Health" && std::string(av->value)!="Stamina"))
            throw std::runtime_error("incorrect damage wrapper binding");
        if(std::string(av->value)=="Stamina"){actor->stamina-=amount;RE::events.push_back("stamina:"+std::to_string(actor->form));return;}
        if(++RE::damageAttempts==RE::throwDamageAt)throw std::runtime_error("damage fixture");
        actor->health-=amount;++actor->damages;
        RE::events.push_back("damage:"+std::to_string(actor->form));
    }
    void operator()(void* machine,std::uint32_t stack,RE::Actor* actor)const {
        if(value==0x988110 || value==0x988120){
            context(static_cast<RE::BSScript::IVirtualMachine*>(machine),stack);require(actor && actor->retained>0,"death actor retained");
            if(value==0x988110){++startCalls;events.push_back("start:"+std::to_string(actor->form));actor->deferred=true;if(unloadAfterStart)actor->loaded=false;deathFault("start",actor);}
            else {++endCalls;events.push_back("end:"+std::to_string(actor->form));deathFault("end",actor);actor->deferred=false;if(confirmDeath && actor->health<=0)actor->dead=true;}
            return;
        }
        if(value!=0x986530)throw std::runtime_error("incorrect alarm binding");
        RE::events.push_back("alarm:"+std::to_string(actor->form));++actor->alarms;
    }
    float operator()(RE::BSScript::IVirtualMachine* machine,RE::VMStackID stack,RE::StaticFunctionTag* tag,float low,float high)const {
        context(machine,stack);require(value==0x9F32C0 && !tag && low==-1 && high==1,"RandomFloat wrapper ABI/arguments");
        events.push_back("random");return ++randomCalls%2?-.25f:.75f;
    }
    bool operator()(RE::BSScript::IVirtualMachine* machine,RE::VMStackID stack,RE::TESObjectREFR* reference,RE::BGSImpactDataSet* form,
        const RE::BSFixedString* node,float x,float y,float z,float length,bool rotate,bool local)const {
        context(machine,stack);auto* a=actor(reference);
        require(value==0x9D06C0 && form==&fixtureImpact && x==-.25f && y==.75f && z==-.3f && length==96 && !rotate && !local,"PlayImpactEffect wrapper ABI/arguments");
        ++impactCalls;impactNodes.push_back(node->value);events.push_back("impact:"+std::to_string(a->form));
        if(killOnImpact)a->dead=true;
        auto action=std::move(onImpact);if(action)action();
        return impactResult;
    }
    std::int32_t operator()(RE::BSScript::IVirtualMachine* machine,RE::VMStackID stack,RE::TESSound* form,RE::TESObjectREFR* reference)const {
        context(machine,stack);auto* a=actor(reference);require(value==0x9EF150 && form==&fixtureSlash,"Sound.Play wrapper ABI/arguments");
        ++soundCalls;if(throwSoundAt==soundCalls)throw std::runtime_error("sound fixture");
        events.push_back("sound:"+std::to_string(a->form));if(unloadOnSound)a->loaded=false;return soundResult;
    }
    void operator()(RE::BSScript::IVirtualMachine* machine,RE::VMStackID stack,RE::BGSReferenceEffect* form,RE::TESObjectREFR* reference,float duration,RE::TESObjectREFR* facing)const {
        context(machine,stack);auto* a=actor(reference);require(value==0x9A4E00 && form==&fixtureSpray && !facing,"VisualEffect.Play wrapper ABI/default facing");
        ++sprayCalls;durations.push_back(duration);events.push_back("spray:"+std::to_string(a->form));
    }
    void operator()(RE::BSScript::IVirtualMachine* vm,RE::VMStackID stack,RE::StaticFunctionTag* tag,RE::TESObjectREFR* reference,const RE::BSFixedString* event)const {
        context(vm,stack);auto* a=actor(reference);require(value==0x9A7F40 && !tag && std::string(event->value)=="RagdollInstant","Debug.SendAnimationEvent exact wrapper and event");
        ++ragdollCalls;events.push_back("ragdoll:"+std::to_string(a->form));deathFault("animation",a);
    }
    void operator()(RE::BSScript::IVirtualMachine* vm,RE::VMStackID stack,RE::TESObjectREFR* ref,RE::Actor* owner,std::int32_t sound)const {
        context(vm,stack);require(value==0x9CE210 && ref==owner && sound==100,"CreateDetectionEvent caster/owner/100");
        require(owner->retained>0,"detection caster retained");++detectCalls;events.push_back("detect");deathFault("detect",owner);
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
#include "../src/buto_tick_log.hpp"
#define spdlog ButoLogRoute
#include "../src/buto_runtime.hpp"
#include "../src/blood_runtime.hpp"
#include "../src/buto_owed_runtime.hpp"
#include "../src/lane_blood_runtime.hpp"
#undef spdlog
#include "../src/buto_tick_runtime.hpp"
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

struct TickFixture:Fixture {
    TickFixture(){
        butoResetCharges();butoLethalDamage.clear();RE::ProcessLists::lists.highActorHandles={a.GetHandle()};
        impactNodes.clear();durations.clear();onImpact={};deathThrowStep.clear();deathThrowActor=0;
        confirmDeath=true;unloadAfterStart=false;throwFinalLog=false;
        startCalls=endCalls=ragdollCalls=nativeDamages=detectCalls=0;lastNativeDamage=0;
        randomCalls=impactCalls=soundCalls=sprayCalls=throwSoundAt=0;impactResult=true;killOnImpact=unloadOnSound=false;soundResult=17;
        RE::TaskQueueInterface::fail=false;RE::TES::references.clear();RE::TES::available=true;RE::TES::enumerating=false;
    }
    ~TickFixture(){butoResetCharges();butoLethalDamage.clear();throwFinalLog=false;}
    std::vector<RE::Actor*> tick(bool native=false,bool detect=true,int cap=6){
        return butoTick(&fixtureVM,stackID,nullptr,&player,0,0,0,0,1,0,3200,600,450,.5f,4,true,&marks,cap,&fixtureImpact,&fixtureSlash,&fixtureSpray,.4f,detect,native);
    }
    std::vector<RE::Actor*> owed(){return butoPulseOwed(nullptr,&player,0,0,0,0,1,0,3200,600,450,.5f,4,true,&marks,6);}
    void empty(){butoPulseOwed(nullptr,nullptr,0,0,0,0,1,0,0,600,0,.5f,4,false,nullptr,0);}
};
void closeTo(float value,float expected,const char* reason){check(std::abs(value-expected)<.003f,reason);}
std::size_t positionOf(const std::string& item){auto it=std::find(events.begin(),events.end(),item);check(it!=events.end(),"expected engine event present");return static_cast<std::size_t>(it-events.begin());}
void orderAndModes(){
    for(bool mode:{false,true}){
        TickFixture f;f.a.health=20;RE::ProcessLists::lists.highActorHandles.push_back(f.b.GetHandle());auto got=f.tick(mode);
        check(got==std::vector<RE::Actor*>({&f.a}),"both modes return proper lethal actor");
        check(detectCalls==1 && f.b.damages==1 && impactCalls==2 && sprayCalls==2,"detect/combat/blood includes lethal and survivor once");
        check(positionOf("detect")<positionOf("damage:257"),"detection before survivor combat");
        check(positionOf("damage:257")<positionOf("impact:257"),"combat before blood");
        if(mode){
            check(positionOf("spray:257")<positionOf("start:256"),"blood before native death");
            check(positionOf("start:256")<positionOf("native_damage:256") && positionOf("native_damage:256")<positionOf("ragdoll:256") && positionOf("ragdoll:256")<positionOf("end:256"),"four death steps exact order");
            check(f.a.dead && !f.a.deferred && startCalls==1 && endCalls==1 && nativeDamages==1 && ragdollCalls==1,"completed native death and released deferred state");
            closeTo(lastNativeDamage,45,"owned charge retained instead of actor hp20");
            check(logs.back().find("completed=1")!=std::string::npos && logs.back().find("charged_damage=45")!=std::string::npos,"native per-step/charged log");
        }else check(!f.a.dead && f.a.health==20 && startCalls==0 && nativeDamages==0 && endCalls==0,"false mode no native death mutation");
        check(butoLethal.empty(),"lethal queue drained same tick");
        check(logs.size()==1 && logs.front().starts_with("ProcessButoTick") && logs.front().find("phase_records=3")!=std::string::npos,"one combined buffered record");
        check(butoTickCapture==nullptr,"capture scope restored");f.at(.1);if(!mode)f.a.dead=true;
        check(f.tick(mode,false,0).empty() && startCalls==(mode?1:0),"drain once, no second death");
        check(f.a.retained==0 && f.b.retained==0,"retained actors released after callback");
    }
}
void cursorAndCleanup(){
    TickFixture f;RE::ProcessLists::lists.highActorHandles={f.a.GetHandle(),f.b.GetHandle(),f.c.GetHandle()};
    check(f.tick(false,false).empty() && detectCalls==0,"detection flag off");
    check(butoTickNode==3 && impactNodes==std::vector<std::string>({"NPC Spine2 [Spn2]","NPC L Clavicle [LClv]","NPC R Clavicle [RClv]"}),"native cursor initial order");
    f.at(.1);f.tick(false,false,0);check(butoTickNode==3 && impactCalls==3,"cap zero no blood/cursor advance");
    check(logs.back().find("phase_records=2")!=std::string::npos,"no blood subrecord at cap zero");
    f.at(.2);f.tick(false,false,2);check(butoTickNode==0 && impactNodes[3]=="NPC Head [Head]" && impactNodes[4]=="NPC Pelvis [Pelv]","cursor continuous and capped nearest blood");
    f.empty();check(butoTickNode==0 && butoCharges.empty() && butoContacts.empty(),"old owed empty cleanup resets cursor/shared contact clocks");
    f.at(3);f.tick(false,false,1);check(butoTickNode==1 && impactNodes.back()=="NPC Spine2 [Spn2]","next barrage starts node zero");
    clearButo("ButoWorldReset");check(butoTickNode==0 && butoLethalDamage.empty(),"world clear resets cursor/death metadata");
    f.at(5);f.tick(false,false,1);clearButo("ButoRevert");check(butoTickNode==0,"revert clear resets cursor");
    f.at(6);f.tick(false,false,1);onImpact=[&]{f.empty();};f.at(6.1);f.tick(false,false,1);check(butoTickNode==0,"in-blood reset cannot be overwritten by late cursor commit");
}
void sharedClockAndOwnedLethal(){
    {TickFixture f;f.owed();f.at(.3);f.tick(false,false,0);closeTo(f.a.health,9820,"tick shares previous owed actor clock");
     f.at(.4);f.owed();closeTo(f.a.health,9775,"owed API shares tick actor clock");check(logs.back().starts_with("ProcessButoPulseOwed"),"standalone native logging unchanged");}
    {TickFixture f;f.a.health=20;f.owed();check(f.a.health==20 && butoLethalDamage.size()==1,"old owed lethal owns damage metadata");
     f.empty();check(butoLethal.size()==1 && butoLethalDamage.size()==1,"zero cleanup preserves pending lethal damage for drain");
     f.a.position.y=-1;f.at(.3);auto got=f.tick(true,false,0);check(got==std::vector<RE::Actor*>({&f.a}) && f.a.dead,"native tick handles existing owed lethal outside lane");closeTo(lastNativeDamage,45,"charge ownership survives departure/cleanup");}
    {TickFixture f;f.a.health=20;f.a.maximumHealth=600;f.a.blocking=true;
     check(f.tick(true,false,0)==std::vector<RE::Actor*>({&f.a}),"blocking lethal completed");closeTo(lastNativeDamage,22.5f,"block-adjusted charged damage carried per lethal");}
    {TickFixture f;f.a.health=20;RE::ProcessLists::lists.highActorHandles.push_back(f.b.GetHandle());onImpact=[&]{f.a.health=90;};
     check(f.tick(true)==std::vector<RE::Actor*>({&f.a}),"healed lethal still completed");closeTo(lastNativeDamage,90,"fresh health bounds owned charge after blood");}
    {TickFixture f;f.a.health=20;f.pulse(45,false);f.a.position.y=-1;f.at(.1);
     check(f.tick(true,false,0).empty() && startCalls==0 && logs.back().find("missing_owned_charge")!=std::string::npos,"unowned fixed-damage legacy queue cannot trigger guessed native damage");}
}
void deathExceptionsAndConfirmation(){
    for(const std::string step:{"start","damage","animation","end"}){
        TickFixture f;f.a.health=20;deathThrowStep=step;check(f.tick(true,false,0).empty(),"partial death never returned for Papyrus impulse");
        check(startCalls==1 && endCalls==1,"at most one EndDeferredKill normal or cleanup attempt");
        check(nativeDamages==(step=="start"?0:1),"no damage replay after failure");
        check(ragdollCalls==((step=="animation" || step=="end")?1:0),"no late animation after prefix failure");
        check(logs.back().find("exception_no_replay")!=std::string::npos,"step exception outcome logged");
        if(step!="end")check(!f.a.deferred,"bounded end cleanup releases gate");
        const auto starts=startCalls,ends=endCalls,damage=nativeDamages;deathThrowStep.clear();f.at(.1);f.tick(true,false,0);
        check(startCalls==starts && endCalls==ends && nativeDamages==damage,"later tick cannot replay a partial native-death attempt");
    }
    {TickFixture f;f.a.health=20;unloadAfterStart=true;check(f.tick(true,false,0).empty(),"unload after start not returned");check(endCalls==1 && !f.a.deferred && nativeDamages==0,"unloaded retained actor still receives bounded end cleanup");}
    {TickFixture f;f.a.health=20;confirmDeath=false;check(f.tick(true,false,0).empty() && !f.a.dead,"all four returns without death proof do not return actor");check(logs.back().find("death_not_confirmed")!=std::string::npos,"essential/deferred death outcome explicit");}
    {TickFixture f;f.a.health=20;deathThrowStep="animation";deathThrowActor=f.a.form;RE::ProcessLists::lists.highActorHandles.push_back(f.b.GetHandle());f.b.health=20;
     auto got=f.tick(true,false,0);check(got==std::vector<RE::Actor*>({&f.b}),"one failed death does not block other completed actors");check(startCalls==2 && endCalls==2,"independent targets each get one start/end");}
}
void filtersAndFaults(){
    for(int mode=0;mode<3;++mode){TickFixture f;f.a.health=20;RE::ProcessLists::lists.highActorHandles.push_back(f.b.GetHandle());onImpact=[&]{if(mode==0)f.a.dead=true;else if(mode==1)f.a.loaded=false;else f.a.deleted=true;};check(f.tick(true).empty() && startCalls==0,"blood-time dead/unloaded/deleted lethal filtered before death");}
    {TickFixture f;const auto n=logs.size();auto got=butoTick(nullptr,stackID,nullptr,&f.player,0,0,0,0,1,0,3200,600,450,.5f,4,true,&f.marks,6,&fixtureImpact,&fixtureSlash,&fixtureSpray,.4f,true,true);
     check(got.empty() && f.a.damages==0 && detectCalls==0 && logs.size()==n+1,"missing VM fails before gameplay with one log");}
    {TickFixture f;deathThrowStep="detect";check(f.tick(true).empty() && f.a.damages==0 && logs.size()==1,"detection exception stops before combat, one log");check(butoTickCapture==nullptr,"exception restores capture scope");}
    {TickFixture f;f.a.health=20;throwFinalLog=true;check(f.tick(true,false,0)==std::vector<RE::Actor*>({&f.a}) && f.a.dead,"log failure does not control native death or return");check(butoTickCapture==nullptr,"log failure cannot leak capture");throwFinalLog=false;f.at(.1);f.owed();check(logs.back().starts_with("ProcessButoPulseOwed"),"standalone log still routed normally");}
    {TickFixture f;RE::ProcessLists::lists.highActorHandles.push_back(f.b.GetHandle());f.a.health=20;throwSoundAt=1;check(f.tick(true)==std::vector<RE::Actor*>({&f.a}) && f.a.dead,"cosmetic exception does not replay/block independent lethal");check(soundCalls==1 && logs.size()==1,"cosmetic prefix attempted once and logged in combined record");}
}
void laneBloodCoverage(){
    {TickFixture f;f.a.dead=true;f.a.health=0;f.a.runtime.currentProcess=nullptr;
     RE::ProcessLists::lists={};RE::TES::references={&f.a};
     auto got=f.tick(true,false,32);
     check(got.empty() && impactCalls==1 && soundCalls==1 && sprayCalls==1,"cell-only corpse gets all three cosmetics");
     check(f.a.damages==0 && f.a.alarms==0 && f.a.combats==0 && f.a.pushes==0 && f.a.animations.empty() && f.a.blockingReads==0 && f.a.variables.empty(),"corpse gets no gameplay routes");
     check(f.marks.adds==0 && butoContacts.empty() && butoCharges.empty() && butoLethal.empty() && butoLethalDamage.empty() && butoDeathAttempted.empty(),"corpse creates no marks/contact/charge/death state");
     check(startCalls==0 && endCalls==0 && nativeDamages==0 && f.a.health==0 && f.a.dead,"corpse death/health unchanged");
     check(f.a.retained==0 && logs.size()==1,"snapshot releases references and produces one log");}
    {TickFixture f;f.a.dead=true;RE::TES::references={&f.a,&f.a,&f.b};RE::ProcessLists::lists.middleHighActorHandles={f.a.GetHandle()};
     f.tick(false,false,32);check(impactCalls==2 && soundCalls==2 && sprayCalls==2,"cell/active duplicate targets processed once");}
    {TickFixture f;RE::ProcessLists::lists={};std::vector<RE::Actor> crowd(40);
     for(std::size_t i=0;i<crowd.size();++i){auto& a=crowd[i];a.form=static_cast<std::uint32_t>(0x2000+i);a.position.y=static_cast<float>(40-i);a.dead=i%2==0;RE::TES::references.push_back(&a);}
     f.tick(false,false,32);
     check(impactCalls==32 && soundCalls==32 && sprayCalls==32 && butoTickNode==2,"mixed living/corpse lane respects caller cap32");
     for(int i=0;i<32;++i)check(events[static_cast<std::size_t>(i)*5+2]=="impact:"+std::to_string(0x2000+39-i),"cap selects nearest actors first across both life states");
     check(f.marks.adds==0 && butoContacts.empty(),"cosmetic-only discovery does not add cell-only actors to gameplay state");
     RE::TES::references.clear();}
    {TickFixture f;RE::ProcessLists::lists={};f.a.position={100,10,0};f.b.position={0,20,0};RE::TES::references={&f.a,&f.b};
     f.tick(false,false,1);check(impactCalls==1 && events[2]=="impact:257","nearest means distance to lane origin, not just forward projection");}
    {TickFixture f;RE::ProcessLists::lists={};f.a.dead=true;f.b.loaded=false;f.c.deleted=true;f.other.position.y=-1;RE::TESObjectREFR nonActor;
     RE::TES::references={nullptr,&nonActor,&f.player,&f.b,&f.c,&f.other,&f.a};
     f.tick(false,false,32);check(impactCalls==1,"None/nonactor/player/unloaded/deleted/outside excluded");}
    {TickFixture f;RE::ProcessLists::lists={};f.a.dead=true;RE::TES::references={&f.a};
     f.tick(false,false,0);check(impactCalls==0 && soundCalls==0 && sprayCalls==0 && butoTickNode==0,"cap zero skips corpses and cursor");
     f.tick(false,false,-1);check(impactCalls==0,"negative cap also skips blood");}
    {TickFixture f;RE::ProcessLists::lists={};f.a.dead=true;RE::TES::references={&f.a};unloadOnSound=true;
     f.tick(false,false,32);check(impactCalls==1 && soundCalls==1 && sprayCalls==0,"corpse unload during sound prevents spray");}
    {TickFixture f;RE::ProcessLists::lists={};RE::TES::references={&f.a};killOnImpact=true;
     f.tick(false,false,32);check(f.a.dead && impactCalls==1 && soundCalls==1 && sprayCalls==1,"becoming dead during FX does not suppress cosmetic remainder");}
    {TickFixture f;RE::TES::available=false;f.tick(false,false,32);check(impactCalls==1,"active handle supplement still works without TES");}
    {TickFixture f;RE::ProcessLists::lists={};f.a.dead=true;f.a.position={0,3500,0};f.b.position={0,3500.01f,0};f.c.position={600,3500,0};f.other.position={600.01f,3500,0};
     RE::TES::references={&f.a,&f.b,&f.c,&f.other};
     butoTick(&fixtureVM,stackID,nullptr,&f.player,0,0,0,0,1,0,3500,600,450,.5f,4,true,&f.marks,32,&fixtureImpact,&fixtureSlash,&fixtureSpray,.4f,false,false);
     check(impactCalls==2,"3500 lane end and width inclusive; beyond excluded");
     check(f.marks.adds==0 && butoContacts.empty(),"lane blood does not mutate contact state");}
}
void essentialTick(){
    for(bool nativeDeath:{false,true}){
        TickFixture f;f.a.essential=true;f.a.health=20;
        check(f.tick(nativeDeath,false,0).empty(),"essential is never returned for either death mode");
        closeTo(f.a.health,-25,"combined tick applies actual essential charge");
        check(startCalls==0 && endCalls==0 && ragdollCalls==0,"essential bypasses all corpse steps");
        check(butoLethal.empty() && f.a.essential && !f.a.dead,"essential stays engine-owned and unqueued");
    }
}
void crowd24(){
    for(bool mode:{false,true}){
        TickFixture f;std::vector<RE::Actor> crowd(24);RE::ProcessLists::lists.highActorHandles.clear();
        for(std::size_t i=0;i<crowd.size();++i){auto& a=crowd[i];a.form=static_cast<std::uint32_t>(0x1000+i);a.position.y=static_cast<float>(i+1);a.health=i%2?10000.f:20.f;RE::actors[a.form]=&a;RE::ProcessLists::lists.highActorHandles.push_back(a.GetHandle());}
        auto got=f.tick(mode);check(got.size()==12,"24-foe fixture returns twelve matching lethals/completed deaths");check(impactCalls==6 && sprayCalls==6 && butoTickNode==1,"24 foes blood cap six/cursor wrap");
        check(startCalls==(mode?12:0) && endCalls==(mode?12:0),"24-foe death mode bounded calls");check(logs.size()==1 && butoLethal.empty(),"24-foe one log and complete drain");
        for(std::size_t i=0;i<crowd.size();++i)check(crowd[i].dead==(mode && i%2==0),"24-foe per-target survival/death exact");
        butoContacts.clear();RE::ProcessLists::lists.highActorHandles.clear();
    }
}
int main(){try{
    orderAndModes();cursorAndCleanup();sharedClockAndOwnedLethal();deathExceptionsAndConfirmation();filtersAndFaults();essentialTick();crowd24();laneBloodCoverage();
    std::cout<<checks<<" combined-tick/split-death production-callback checks passed (mock engine; no game)\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
