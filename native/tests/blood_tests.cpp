// Compile the production callback against fake engine entry points. This proves
// call/control-flow contracts, not Windows ABI execution or visible effects.
#include <fmt/format.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
using DWORD=std::uint32_t;
struct LARGE_INTEGER {std::int64_t QuadPart=0;};
void QueryPerformanceFrequency(LARGE_INTEGER* value){value->QuadPart=1000000;}
std::int64_t qpc() noexcept {static std::atomic<std::int64_t> ticks=0;return ++ticks;}
DWORD GetCurrentThreadId(){return 1;}
std::vector<std::string> logs,events;
bool throwLog=false;
namespace spdlog {
template<class... T> void info(fmt::format_string<T...> pattern,T&&... args) {
    if(throwLog)throw std::runtime_error("log fixture");
    logs.push_back(fmt::format(pattern,std::forward<T>(args)...));
}
}
namespace RE {
namespace BSScript {struct IVirtualMachine {};}
using VMStackID=std::uint32_t;
struct StaticFunctionTag {};
struct BSFixedString {const char* value;};
struct BGSImpactDataSet {};struct TESSound {};struct BGSReferenceEffect {};
struct TESObjectREFR {virtual ~TESObjectREFR()=default;};
struct Actor:TESObjectREFR {
    std::uint32_t form=0;bool dead=false,loaded=true,deleted=false;int retained=0;
    std::uint32_t GetFormID()const{return form;}
    bool IsDead()const{return dead;}bool IsDeleted()const{return deleted;}bool Is3DLoaded()const{return loaded;}
};
template<class T> struct NiPointer {
    T* value;
    explicit NiPointer(T* p):value(p){if(value)++value->retained;}
    ~NiPointer(){if(value)--value->retained;}
};
struct TaskQueueInterface {
    static inline bool fail=false;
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
RE::Actor* actor(RE::TESObjectREFR* reference){auto* target=dynamic_cast<RE::Actor*>(reference);require(target && target->retained>0,"actor lifetime must be retained across engine calls");return target;}
namespace REL {
struct Offset {std::uint64_t value;};
template<class Fn> struct Relocation {
    std::uint64_t value;
    explicit Relocation(Offset offset):value(offset.value){}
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
};
}
namespace {
#include "../src/blood_runtime.hpp"
}
unsigned checks=0;
void check(bool pass,const char* message){++checks;require(pass,message);}
struct Fixture {
    RE::Actor a,b,c,player;
    Fixture(){a.form=1;b.form=2;c.form=3;player.form=0x14;logs.clear();events.clear();impactNodes.clear();durations.clear();
        randomCalls=impactCalls=soundCalls=sprayCalls=throwSoundAt=0;impactResult=true;killOnImpact=unloadOnSound=throwLog=false;soundResult=17;RE::TaskQueueInterface::fail=false;}
    std::int32_t call(std::vector<RE::Actor*> targets,std::int32_t index=0,float duration=.4f) {
        return butoBlood(&fixtureVM,stackID,nullptr,std::move(targets),&fixtureImpact,&fixtureSlash,&fixtureSpray,duration,index);
    }
};
void exactRoutingAndCycle() {
    Fixture f;
    const auto next=f.call({&f.a,&f.b,&f.c,&f.player,&f.a,&f.b},4);
    check(next==0,"return next node after six eligible entries starting Pelvis");
    check(impactNodes==std::vector<std::string>({"NPC Pelvis [Pelv]","NPC Spine2 [Spn2]","NPC L Clavicle [LClv]","NPC R Clavicle [RClv]","NPC Head [Head]","NPC Pelvis [Pelv]"}),"five exact node spellings and wrap");
    check(impactCalls==6 && soundCalls==6 && sprayCalls==6 && randomCalls==12,"duplicates/player preserved; two random calls per impact");
    check(std::vector<std::string>(events.begin(),events.begin()+5)==std::vector<std::string>({"random","random","impact:1","sound:1","spray:1"}),"per-target RNG/impact/sound/spray order");
    check(events[5]=="random" && events[7]=="impact:2","array order preserved");
    check(durations==std::vector<float>(6,.4f),"spray duration passed unchanged");
    check(f.a.retained==0 && f.b.retained==0,"temporary actor retention released");
    check(logs.size()==1 && logs.back().find("next_node=0")!=std::string::npos && logs.back().find("sound_id=17")!=std::string::npos,"one buffered log with dispatch outcomes");
}
void filteringAndBounds() {
    Fixture f;f.a.dead=true;f.b.loaded=false;f.c.deleted=true;
    check(f.call({nullptr,&f.a,&f.b,&f.c,&f.player},-1)==0,"skipped entries do not consume impactNodes; negative index normalizes");
    check(impactCalls==1 && soundCalls==1 && sprayCalls==1 && impactNodes.front()=="NPC Pelvis [Pelv]","only live loaded nondeleted entry receives cosmetics");
    check(f.call({},std::numeric_limits<std::int32_t>::min())==2,"INT_MIN index safe normalization");
    check(f.call({},std::numeric_limits<std::int32_t>::max())==2,"INT_MAX index safe normalization");
    check(f.call({},5)==0 && f.call({},-5)==0,"empty arrays still return normalized cycle index");
}
void optionalParts() {
    for(unsigned mask=0;mask<8;++mask) {
        Fixture f;
        const auto next=butoBlood(&fixtureVM,stackID,nullptr,{&f.a},mask&1?&fixtureImpact:nullptr,mask&2?&fixtureSlash:nullptr,mask&4?&fixtureSpray:nullptr,.4f,0);
        check(next==1,"index advances once per eligible target even when components are None");
        check(impactCalls==static_cast<int>(mask&1) && soundCalls==static_cast<int>((mask>>1)&1) && sprayCalls==static_cast<int>((mask>>2)&1),"each None skips only its own component");
        check(randomCalls==((mask&1)?2:0) && logs.size()==1,"no random calls without impact; one log for every component combination");
    }
}
void failuresAndDuration() {
    Fixture f;impactResult=false;soundResult=0;
    check(f.call({&f.a})==1 && sprayCalls==1,"impact false/sound0 do not suppress remaining cosmetics");
    check(logs.back().find("impact_result=false")!=std::string::npos && logs.back().find("sound_id=0")!=std::string::npos,"return values logged without claiming visible/audible success");
    f.call({&f.a},0,-1.f);check(durations.back()==-1,"negative Papyrus infinite duration preserved");
    const int before=sprayCalls;f.call({&f.a},0,std::numeric_limits<float>::quiet_NaN());
    check(sprayCalls==before && impactCalls==3 && soundCalls==3,"NaN skips spray only, preserves independent components");
    check(logs.back().find("invalid_spray_duration_skipped")!=std::string::npos,"invalid duration diagnostic");
    killOnImpact=true;f.call({&f.a});check(soundCalls==3 && sprayCalls==before,"target dying after impact skips remaining parts");
    f.a.dead=false;killOnImpact=false;unloadOnSound=true;f.call({&f.a});check(sprayCalls==before,"unload after sound prevents spray");
}
void exceptionsAndNoReplay() {
    Fixture f;throwSoundAt=2;
    check(f.call({&f.a,&f.b,&f.c})==2,"partial exception returns consumed prefix index including current target");
    check(impactCalls==2 && soundCalls==2 && sprayCalls==1,"exception does not replay prefix or touch later target");
    check(logs.size()==1 && logs.back().find("exception_no_replay")!=std::string::npos,"exception contained and logged once after loop");
    Fixture g;RE::TaskQueueInterface::fail=true;check(g.call({&g.a},3)==3 && impactCalls==0 && logs.size()==1,"queue probe failure has no effects and cannot escape VM");
    RE::TaskQueueInterface::fail=false;
    check(butoBlood(nullptr,stackID,nullptr,{&g.a},&fixtureImpact,&fixtureSlash,&fixtureSpray,.4f,4)==4 && impactCalls==0,"missing VM fails before native wrapper invocation");
    throwLog=true;check(g.call({&g.a})==1 && sprayCalls==1,"log exception cannot escape or undo completed FX");throwLog=false;
}
int main(){try{exactRoutingAndCycle();filteringAndBounds();optionalParts();failuresAndDuration();exceptionsAndNoReplay();}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}std::cout<<checks<<" actual blood callback checks passed (mock engine; no game)\n";}
