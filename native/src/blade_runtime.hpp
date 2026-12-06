// Additive blade-only adapter. Existing gameplay native bodies stay untouched.
#include "blade_controller.hpp"
#include "blade_planck.hpp"
#include "blade_higgs.hpp"
#include "blade_rumble.hpp"
#include "rumble_mail.hpp"
#include "blade_dispatch.hpp"
#include "blade_window.hpp"
#include "higgs_interface.hpp"
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <thread>

namespace blade = shinso::blade;
struct BladeVRInterface {
    std::uint32_t version,sourceVersion,targetVersion;
    bool(*isActionsEnabled)();
    using Callback=void(*)(std::uint32_t,vr::VRControllerState_t*,std::uint32_t,bool&);
    void(*registerController)(SKSE::PluginHandle,std::int32_t,Callback);
    void(*registerPoses)(SKSE::PluginHandle,std::int32_t,void*);
};
static_assert(offsetof(BladeVRInterface,isActionsEnabled)==0x10);
static_assert(offsetof(BladeVRInterface,registerController)==0x18);
static_assert(sizeof(vr::VRControllerState_t)==64);
static_assert(sizeof(SKSE::ModCallbackEvent)==0x20);
static_assert(offsetof(SKSE::ModCallbackEvent,numArg)==0x10);
static_assert(offsetof(SKSE::ModCallbackEvent,sender)==0x18);
static_assert(offsetof(vr::VRControllerState_t,ulButtonPressed)==8);
static_assert(offsetof(RE::BSOpenVR,vrSystem)==0x208);
// VR constructor 5B50EF calls GetCurrentThreadId; 5B50F5 stores [this+20].
// Engine's own thread comparison at 1562D7 reads the same field. Not flat +28.
static_assert(offsetof(RE::Main,threadID)==0x20);
static_assert(static_cast<int>(vr::k_EButton_SteamVR_Trigger)==33);
std::atomic<shinso::higgs::IHiggsInterface001*> bladeHiggs{nullptr};
std::atomic<std::uint32_t> bladeHiggsBuild{0};
std::atomic_bool bladeDataLoaded{false};
std::atomic_bool bladeAvailable{false},bladeWorldReady{true};
double bladeSeconds(std::int64_t value) noexcept {
    LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
    return hz.QuadPart>0?static_cast<double>(value)/static_cast<double>(hz.QuadPart):0;
}
std::atomic<std::uint32_t> bladeLoadMainThread{0},bladeControllerThread{0},bladeWatchdogThread{0};
std::uint32_t bladeEngineMainThread() noexcept {
    try{if(auto* main=RE::Main::GetSingleton())return main->threadID;}catch(...){}
    return 0;
}
bool bladeOnMain() {
    const auto expected=bladeLoadMainThread.load();
    return expected && expected==GetCurrentThreadId() && expected==bladeEngineMainThread();
}
struct BladeEngine {
    struct Resources {
        RE::NiPointer<RE::Actor> owner;
        RE::TESObjectWEAP* base=nullptr;RE::TESObjectWEAP* extended=nullptr;
        mutable bool inventoryVerified=false;
        bool nativePlanck=false;
        std::array<double,3> baseline{};
        bool valid()const noexcept{return owner && base && extended && base!=extended;}
    };
    blade::PlanckGate<PlanckInterface> gate;
    blade::HiggsDelayGate<shinso::higgs::IHiggsInterface001> higgsGate;
    // HIGGS is optional: its result is logged, never returned as a failure.
    void releaseHiggs() noexcept {
        const bool before=higgsGate.pending();const bool ok=higgsGate.restore();
        if(before)try{spdlog::info("BladeHiggsRestore qpc={} thread={} success={} baseline={}",qpc(),GetCurrentThreadId(),ok,higgsGate.baseline());}catch(...){}
    }
    bool releaseSettings() noexcept {
        releaseHiggs();
        const auto before=gate.pending();const bool ok=gate.restore();
        if(before)try{spdlog::info("BladePlanckRestore qpc={} thread={} pending_before={} pending_after={} success={} baseline=cached_ini",qpc(),GetCurrentThreadId(),before,gate.pending(),ok);}catch(...){}
        return ok;
    }
    bool admit(const Resources& r) noexcept {
        if(!releaseSettings())return false;
        auto* higgs=bladeHiggsBuild.load()>=blade::HiggsDelayGate<shinso::higgs::IHiggsInterface001>::minBuild?bladeHiggs.load():nullptr;
        const bool configured=higgsGate.configure(higgs);
        try{spdlog::info("BladeHiggsGate configured={} active={} build={} baseline={}",configured,higgsGate.active(),bladeHiggsBuild.load(),higgsGate.baseline());}catch(...){}
        return !r.nativePlanck || gate.configure(planck.load(),r.baseline);
    }
    bool maintainSettings(const Resources& r,bool extended) noexcept {
        higgsGate.apply(extended);
        return !r.nativePlanck || gate.apply(extended);
    }
    std::int64_t clock()const noexcept{return qpc();}
    blade::Observation observe(const Resources& r,bool instrument) {
        blade::Observation out;out.qpc=qpc();out.onMain=bladeOnMain();
        if(!out.onMain || !bladeWorldReady.load() || !r.valid())return out;
        auto* owner=r.owner.get();
        if(owner!=RE::PlayerCharacter::GetSingleton() || owner->IsDeleted() || !owner->Is3DLoaded())return out;
        if(!r.inventoryVerified) {
            const auto inventory=owner->GetInventoryCounts([&](RE::TESBoundObject& item){return &item==r.base || &item==r.extended;});
            const auto base=inventory.find(r.base),extended=inventory.find(r.extended);
            if(base==inventory.end() || extended==inventory.end() || base->second<=0 || extended->second<=0)return out;
            r.inventoryVerified=true;
        }
        out.valid=true;
        const auto health=owner->GetActorValue(RE::ActorValue::kHealth);
        out.alive=!owner->IsDead() && !owner->IsBleedingOut() && std::isfinite(health) && health>0;
        auto* equipped=owner->GetEquippedObject(false);
        out.equippedId=equipped?equipped->GetFormID():0;
        out.equipped=equipped==r.base?blade::Form::base:(equipped==r.extended?blade::Form::extended:blade::Form::other);
        if(auto* ui=RE::UI::GetSingleton())out.menu=ui->GameIsPaused() || ui->IsItemMenuOpen() || ui->IsApplicationMenuOpen() || ui->IsModalMenuOpen() || ui->IsMenuOpen("Dialogue Menu");
        else out.menu=true;
        if(auto* open=RE::BSOpenVR::GetSingleton()) {
            // Only the public IVRSystem prefix through slot21 is used. Its ABI
            // matches source1.0.12 and the pinned SDK header; see route audit.
            if(auto* system=open->vrSystem) {
                out.device=system->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_RightHand);
                out.connected=out.device!=vr::k_unTrackedDeviceIndexInvalid && system->IsTrackedDeviceConnected(out.device);
            }
        }
        if(instrument)if(auto* root=owner->Get3D(false))out.node=reinterpret_cast<std::uintptr_t>(root->GetObjectByName(RE::BSFixedString{"WEAPON"}));
        // Author getter assumes hands exist. They are process-lifetime objects
        // initialized during DataLoaded, before a loaded player can use Begin.
        if(auto* api=bladeHiggs.load();instrument && api && bladeDataLoaded.load())out.body=reinterpret_cast<std::uintptr_t>(api->GetWeaponRigidBody(false));
        return out;
    }
    void equip(const Resources& r,bool extended) {
        if(!bladeOnMain() || !bladeWorldReady.load())throw std::runtime_error("blade equip outside main/world");
        auto* manager=RE::ActorEquipManager::GetSingleton();
        if(!manager)throw std::runtime_error("no equip manager");
        if(r.nativePlanck) {
            const auto start=qpc();const bool ok=gate.apply(extended);
            try{spdlog::info("BladePlanckGate start_qpc={} end_qpc={} thread={} open={} success={} pending={} baseline=cached_ini stage=before_equip",start,qpc(),GetCurrentThreadId(),extended,ok,gate.pending());}catch(...){}
            if(!ok)throw std::runtime_error("PLANCK gate failed before equip");
        }
        if(higgsGate.active()) {
            const bool ok=higgsGate.apply(extended);
            try{spdlog::info("BladeHiggsGate open={} success={} pending={} baseline={} stage=before_equip",extended,ok,higgsGate.pending(),higgsGate.baseline());}catch(...){}
        }
        manager->EquipObject(r.owner.get(),extended?r.extended:r.base,nullptr,1,nullptr,true,false,false,false);
    }
    std::uint32_t targetId(const Resources& r,bool extended)const {return (extended?r.extended:r.base)->GetFormID();}
    void event(const Resources& r,bool extend,std::int32_t token) {
        if(!bladeOnMain() || !bladeWorldReady.load())throw std::runtime_error("blade event outside main/world");
        auto* events=SKSE::GetModCallbackEventSource();if(!events)throw std::runtime_error("no mod event source");
        SKSE::ModCallbackEvent ev{RE::BSFixedString{"ShinsoBladeSwap"},RE::BSFixedString{extend?"extend":"retract"},static_cast<float>(token),r.owner.get()};
        events->SendEvent(&ev);
    }
    void logEdge(const blade::EdgeRecord& e,std::uint64_t lost) {
        LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
        spdlog::info("BladeTriggerEdge generation={} epoch={} device={} pressed={} edge_qpc={} edge_thread={} qpc_hz={} lost_edges={} vrik_comparison=external_timestamped_papyrus_samples",e.key.token,e.key.epoch,e.key.device,e.input.down,e.input.edgeQpc,e.input.edgeThread,hz.QuadPart,lost);
    }
    void logStatus(std::int32_t token,std::uint64_t epoch,const char* status) {
        spdlog::info("BladeSession generation={} epoch={} qpc={} thread={} status={}",token,epoch,qpc(),GetCurrentThreadId(),status);
    }
    void log(const blade::TransitionLog& t) {
        LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
        spdlog::info("ShinsoBladeSwap generation={} epoch={} serial={} action={} requested_form={:08X} form_at_request_return={:08X} readback_form={:08X} edge_qpc={} edge_thread={} qpc_hz={} service_qpc={} service_thread={} equip_request_qpc={} equip_return_qpc={} equipped_readback_qpc={} weapon_node_observation_qpc={} weapon_node={:X} higgs_body_observation_qpc={} higgs_body={:X} collision_ready=unknown event_attempted={} event_returned={} status={} vrik_comparison=external_timestamped_papyrus_samples",
            t.token,t.epoch,t.serial,t.extend?"extend":"retract",t.requestedForm,t.returnForm,t.readbackForm,t.input.edgeQpc,t.input.edgeThread,hz.QuadPart,t.service,t.serviceThread,t.request,t.returned,t.readback,t.nodeQpc,t.node,t.bodyQpc,t.body,t.eventAttempted,t.eventSent,t.status);
    }
};
BladeEngine bladeEngine;
// One process-lifetime controller avoids releasing a retained game Actor from
// static CRT teardown after Skyrim has destroyed its runtime (HIGGS author pattern).
auto& bladeController=*new blade::Controller<BladeEngine>{bladeEngine};
blade::DispatchGate bladeDispatch;
auto& bladeMailbox=*new blade::Mailbox;
LRESULT bladeWindowReceive(void*,HWND,UINT,WPARAM,LPARAM)noexcept;
auto& bladeEndpoint=*new blade::WindowEndpoint{bladeWindowReceive,nullptr,"ShinsoNative.BladeMain.5_2"};
std::atomic_bool bladeBootstrapAttempted{false};
std::atomic<std::uint64_t> bladeQueueFailures{0};
std::atomic<std::uint32_t> bladeLastPostError{0};
std::mutex bladeTimerMutex;
std::condition_variable_any bladeTimerCV;
// Take the watchdog's mutex before notifying, so a wake-up cannot fall between its
// predicate check and its wait. Never call while holding bladeTimerMutex.
void bladeWake() noexcept {
    try { std::lock_guard guard(bladeTimerMutex); } catch (...) {}
    bladeTimerCV.notify_all();
}
blade::RumbleMail bladeRumbleMail;
void bladeServeRumble() noexcept;
void bladeQueue() noexcept {
    try {
        const auto key=bladeController.key();
        if(!key.token || !bladeWorldReady.load() || !bladeMailbox.ready())return;
        const auto stamp=qpc();
        const auto result=bladeMailbox.request(key,bladeSeconds(stamp),stamp,GetCurrentThreadId(),[](const blade::Mail& mail){return bladeEndpoint.post(mail);});
        if(result.decision==blade::MailDecision::postFailed){bladeLastPostError.store(result.error);++bladeQueueFailures;}
    }catch(...){++bladeQueueFailures;}
}
void bladeMaintenance()noexcept {
    try {
        const auto stamp=qpc();const auto now=bladeSeconds(stamp);
        if(bladeMailbox.proof()==blade::Proof::awaitingMain) {
            const auto main=bladeEngineMainThread();
            const auto result=bladeMailbox.probe(main,now,stamp,GetCurrentThreadId(),[](const blade::Mail& mail){return bladeEndpoint.post(mail);});
            if(result.decision!=blade::MailDecision::deferred && result.decision!=blade::MailDecision::none)
                try{spdlog::info("BladeDeliverySelfCheck phase=post ticket={} posted_qpc={} received_qpc=0 poster_thread={} window_owner_thread={} load_game_thread={} engine_game_thread={} error={} decision={}",result.mail.ticket,result.mail.postedQpc,GetCurrentThreadId(),bladeEndpoint.owner(),bladeLoadMainThread.load(),main,result.error,blade::mailDecisionName(result.decision));}catch(...){}
        }
        const auto key=bladeController.key();const auto expired=bladeMailbox.expire(key,now);
        if(expired.expired) {
            try{spdlog::warn("BladeServiceTimeout generation={} epoch={} ticket={} posted_qpc={} received_qpc=0 qpc={} timeout_ms=2000 actor_writes=0",expired.key.token,expired.key.epoch,expired.mail.ticket,expired.mail.postedQpc,stamp);}catch(...){}
            bladeController.dispatchFailure(expired.key);
        }
        if(bladeMailbox.proof()==blade::Proof::failed && key.token && !bladeMailbox.executing()) {
            try{spdlog::warn("BladeTransportFailed generation={} epoch={} qpc={} actor_writes=0 reconcile=required",key.token,key.epoch,stamp);}catch(...){}
            bladeController.dispatchFailure(key);
        }
        bladeQueue();
    }catch(...){}
}
// Declared last: its destructor stops/joins before the state it reads is freed.
std::jthread bladeWatchdog;
void bladeBootstrap()noexcept {
    if(!bladeAvailable.load() || bladeBootstrapAttempted.exchange(true))return;
    try {
        const auto thread=GetCurrentThreadId();const auto expected=bladeLoadMainThread.load();
        const auto created=bladeEndpoint.create(expected);
        const auto owner=bladeEndpoint.owner();
        const auto bound=created.accepted && bladeMailbox.bind(thread,owner,expected);
        if(!bound)bladeMailbox.fail();
        try{spdlog::info("BladeWindowBootstrap qpc={} thread={} window_owner_thread={} load_game_thread={} engine_game_thread={} created={} error={} bound={} source=InputLoaded actor_writes=0",qpc(),thread,owner,expected,bladeEngineMainThread(),created.accepted,created.error,bound);}catch(...){}
        bladeWake();
    }catch(...){bladeMailbox.fail();bladeWake();}
}
LRESULT bladeWindowReceive(void*,HWND window,UINT message,WPARAM w,LPARAM l)noexcept {
    std::uint64_t executing=0;
    try {
        if(message==blade::probeMessage || message==blade::serviceMessage) {
            const auto stamp=qpc();const auto thread=GetCurrentThreadId();const auto main=bladeEngineMainThread();
            const auto owner=GetWindowThreadProcessId(window,nullptr);const auto loadMain=bladeLoadMainThread.load();
            const auto kind=message==blade::probeMessage?blade::MailKind::probe:blade::MailKind::service;
            if(window!=bladeEndpoint.handle())return 0;
            const auto result=bladeMailbox.receive(kind,static_cast<std::uint64_t>(w),static_cast<std::uint64_t>(l),bladeController.key(),thread,owner,loadMain,main);
            const auto& mail=result.mail;
            const auto latency=mail.postedQpc>0?1000*bladeSeconds(stamp-mail.postedQpc):-1;
            if(kind==blade::MailKind::probe) {
                try{spdlog::info("BladeDeliverySelfCheck phase=receive ticket={} posted_qpc={} received_qpc={} receipt_latency_ms={} thread={} window_owner_thread={} load_game_thread={} engine_game_thread={} decision={}",static_cast<std::uint64_t>(w),mail.postedQpc,stamp,latency,thread,owner,loadMain,main,blade::mailDecisionName(result.decision));}catch(...){}
                bladeWake();return 0;
            }
            const auto guard=result.decision==blade::MailDecision::execute?bladeDispatch.select(mail.key,bladeController.key(),thread,loadMain,main,bladeSeconds(stamp)):blade::Dispatch::stale;
            try{spdlog::info("BladeServiceEntry ticket={} generation={} epoch={} posted_qpc={} received_qpc={} receipt_latency_ms={} poster_thread={} thread={} window_owner_thread={} load_game_thread={} engine_game_thread={} controller_thread={} watchdog_thread={} source=window_message decision={} guard_decision={}",static_cast<std::uint64_t>(w),mail.key.token,mail.key.epoch,mail.postedQpc,stamp,latency,mail.posterThread,thread,owner,loadMain,main,bladeControllerThread.load(),bladeWatchdogThread.load(),blade::mailDecisionName(result.decision),blade::dispatchName(guard));}catch(...){}
            if(result.decision==blade::MailDecision::execute) {
                executing=mail.ticket;
                if(guard==blade::Dispatch::gameThread){bladeController.service(mail.key,bladeSeconds(stamp),stamp,thread);bladeServeRumble();}
                bladeMailbox.complete(executing);executing=0;
            }
            // No posting here: let MainLoop advance and the off-handler watchdog
            // request later readback/debounce passes. Otherwise its pump can spin.
            return 0;
        }
        if(message==WM_NCDESTROY && window==bladeEndpoint.handle()) {
            bladeMailbox.fail();bladeWake();
            try{spdlog::warn("BladeWindowLost qpc={} thread={} actor_writes=0",qpc(),GetCurrentThreadId());}catch(...){}
        }
    }catch(...) {
        if(executing)bladeMailbox.complete(executing);
        bladeMailbox.fail();bladeWake();
    }
    return DefWindowProcA(window,message,w,l);
}
void bladeInput(std::uint32_t device,vr::VRControllerState_t* state,std::uint32_t size,bool&) noexcept {
    try {
        bladeControllerThread.store(GetCurrentThreadId());
        if(!bladeAvailable.load() || !bladeWorldReady.load() || !state || size<sizeof(vr::VRControllerState_t))return;
        const auto key=bladeController.key();if(!key.token || key.device==vr::k_unTrackedDeviceIndexInvalid || key.device!=device)return;
        const auto stamp=qpc();const auto thread=GetCurrentThreadId();
        const bool down=(state->ulButtonPressed&vr::ButtonMaskFromId(vr::k_EButton_SteamVR_Trigger))!=0;
        if(bladeController.sample(key,down,bladeSeconds(stamp),stamp,thread))bladeQueue();
    }catch(...){}
}
void bladeReset(const char* reason,bool ready) noexcept {
    bladeWorldReady.store(false);bladeRumbleMail.clear();bladeController.worldReset();bladeWorldReady.store(ready);bladeWake();
    try{spdlog::info("BladeWorldReset reason={} actor_writes=0 state=papyrus_reconcile ready={}",reason,ready);}catch(...){}
}
void bladeMessages(SKSE::MessagingInterface::Message* message) noexcept {
    if(message && message->type==SKSE::MessagingInterface::kPreLoadGame)bladeReset("preload",false);
    messagesV4(message);
    if(!message)return;
    try {
        using M=SKSE::MessagingInterface;
        if(message->type==M::kInputLoaded){bladeBootstrap();return;}
        if(message->type==M::kDataLoaded){bladeDataLoaded.store(true);return;}
        if(message->type==M::kPreLoadGame)return;
        if(message->type==M::kPostLoadGame || message->type==M::kNewGame){bladeReset("postload_or_newgame",true);return;}
        if(message->type==M::kPostPostLoad) {
            struct Packet{void*(*get)(unsigned)=nullptr;} packet;
            const auto* messaging=SKSE::GetMessagingInterface();
            if(messaging && messaging->Dispatch(0xF9279A57,&packet,sizeof(packet),"HIGGS") && packet.get)
                bladeHiggs.store(static_cast<shinso::higgs::IHiggsInterface001*>(packet.get(1)));
            auto* api=bladeHiggs.load();
            if(api)bladeHiggsBuild.store(api->GetBuildNumber());
            spdlog::info("Blade HIGGS optional_body_observation={} build={} collision_delay_gate={} collision_ready=unknown",api!=nullptr,bladeHiggsBuild.load(),bladeHiggsBuild.load()>=blade::HiggsDelayGate<shinso::higgs::IHiggsInterface001>::minBuild);
        }
    }catch(...){bladeHiggs.store(nullptr);bladeHiggsBuild.store(0);}
}
void bladeRevert(SKSE::SerializationInterface* api) noexcept {bladeReset("revert",bladeWorldReady.load());revertV4(api);}
bool bladeInit(const SKSE::LoadInterface* skse) noexcept {
    try {
        // Standard SKSEVR Steam loader: main CRT HookMain -> LoadLibrary ->
        // SKSE initialize -> PluginManager -> this plugin's Load. Cross-check
        // against Main::threadID on every service/write; never promote a worker.
        const auto loadThread=GetCurrentThreadId();bladeLoadMainThread.store(loadThread);
        spdlog::info("BladeGameThreadLoad game_thread={} load_thread={} qpc={} source=sksevr_steam_loader_HookMain crosscheck=Main_threadID_VR_20",loadThread,loadThread,qpc());
        auto* vr=static_cast<BladeVRInterface*>(skse->QueryInterface(0x10));
        if(!vr){spdlog::warn("Blade unavailable: missing SKSE VR interface");return false;}
        if(vr->version!=1 || vr->sourceVersion!=0x01000C00 || !vr->registerController){spdlog::warn("Blade unavailable: VR ABI version={} source={:X} target={:X} callback={}",vr->version,vr->sourceVersion,vr->targetVersion,vr->registerController!=nullptr);return false;}
        if(!SKSE::GetModCallbackEventSource()){spdlog::warn("Blade unavailable: missing mod-event interface");return false;}
        bladeWatchdog=std::jthread([](std::stop_token stop){
            bladeWatchdogThread.store(GetCurrentThreadId());
            while(!stop.stop_requested()) {
                std::unique_lock lock(bladeTimerMutex);
                if(!bladeController.key().token && !bladeMailbox.needsWatchdog())bladeTimerCV.wait(lock,stop,[]{return bladeController.key().token!=0 || bladeMailbox.needsWatchdog();});
                else bladeTimerCV.wait_for(lock,stop,std::chrono::milliseconds(50),[]{return false;});
                lock.unlock();if(!stop.stop_requested())bladeMaintenance();
                if(const auto lost=bladeQueueFailures.exchange(0);lost){try{spdlog::warn("Blade message post failed count={} last_error={}; watchdog retries within delivery deadline",lost,bladeLastPostError.load());}catch(...){}}
            }
        });
        vr->registerController(SKSE::GetPluginHandle(),0,bladeInput);
        bladeAvailable.store(true);
        spdlog::info("Blade listener registered sort=0 source_abi={:X} target_abi={:X} watchdog_ms=50 stale_ms=500 readback_timeout_ms=2000 hooks=0 serialized_records=0",vr->sourceVersion,vr->targetVersion);
        return true;
    }catch(...){return false;}
}
std::int32_t bladeBegin(RE::StaticFunctionTag*,RE::Actor* owner,RE::TESObjectWEAP* base,RE::TESObjectWEAP* extended,float debounce) noexcept {
    try {
        if(!bladeAvailable.load() || !bladeWorldReady.load() || !bladeMailbox.ready()) {
            try{spdlog::warn("BladeBeginRefused qpc={} proof={} actor_writes=0",qpc(),static_cast<unsigned>(bladeMailbox.proof()));}catch(...){}
            return -2;
        }
        const auto token=bladeController.begin({RE::NiPointer<RE::Actor>{owner},base,extended},bladeSeconds(qpc()),debounce);
        try{spdlog::info("BladeBegin generation={} valid_owner={} valid_forms={} debounce={} qpc={}",token,owner!=nullptr,base && extended && base!=extended,debounce,qpc());}catch(...){}
        if(token>0){bladeWake();bladeQueue();}return token;
    }catch(...){return -1;}
}
std::int32_t bladeBeginPlanck(RE::StaticFunctionTag*,RE::Actor* owner,RE::TESObjectWEAP* base,RE::TESObjectWEAP* extended,float swing,float stab,float hand,float debounce) noexcept {
    try {
        const std::array<double,3> baseline{swing,stab,hand};
        if(!bladeAvailable.load() || !bladeWorldReady.load() || !bladeMailbox.ready() ||
           !planck.load() || !blade::PlanckGate<PlanckInterface>::valid(baseline))return -2;
        if(planckBuild.load() < 80000) {
            try{spdlog::warn("BladeBeginPlanck refused: PLANCK build {} lacks the 0.8.0 settings API; Papyrus gate used",planckBuild.load());}catch(...){}
            return -2;
        }
        BladeEngine::Resources resources{RE::NiPointer<RE::Actor>{owner},base,extended};
        resources.nativePlanck=true;resources.baseline=baseline;
        const auto token=bladeController.begin(std::move(resources),bladeSeconds(qpc()),debounce);
        try{spdlog::info("BladeBeginPlanck generation={} qpc={} baseline_swing={} baseline_stab={} baseline_hand={} ini_reads=0",token,qpc(),swing,stab,hand);}catch(...){}
        if(token>0){bladeWake();bladeQueue();}return token;
    }catch(...){return -1;}
}
bool bladeSuspend(RE::StaticFunctionTag*,std::int32_t token,bool value) noexcept {
    try{if(!bladeController.suspend(token,value))return false;bladeQueue();return value?bladeController.baseConfirmed(token):true;}catch(...){return false;}
}
std::int32_t bladeState(RE::StaticFunctionTag*,std::int32_t token) noexcept {return bladeController.state(token);}
bool bladeEnd(RE::StaticFunctionTag*,std::int32_t token) noexcept {
    try{if(!bladeController.end(token))return false;bladeQueue();return bladeController.baseConfirmed(token);}catch(...){return false;}
}
std::int32_t bladeScanStamp(RE::StaticFunctionTag*,std::int32_t token) noexcept {
    try{return bladeController.scanStamp(token,bladeSeconds(qpc()));}catch(...){return 0;}
}
// Same engine queue used by PLANCK's PlayMeleeImpactRumble. No direct OpenVR
// pulse, settings writes, private VRIK binding, additional service or hook.
bool bladeDeliverRumble(std::int32_t token,std::int32_t stamp) noexcept {
    try {
        if(!bladeOnMain() || !bladeWorldReady.load() || stamp<=0 || bladeScanStamp(nullptr,token)!=stamp)return false;
        auto* player=RE::PlayerCharacter::GetSingleton();
        if(!player || player->IsDeleted() || !player->Is3DLoaded() || player->IsDead())return false;
        const auto base=REL::Module::get().base();
        // Setting values in supported VR 1.4.15.0; independently named/decoded offline.
        shinso::blade::RumbleInput input;
        input.enabled=*reinterpret_cast<const bool*>(base+0x1EB01B0);
        input.motion=*reinterpret_cast<const bool*>(base+0x1E717A8);
        input.intensityModifier=*reinterpret_cast<const float*>(base+0x1EC58E8);
        input.durationModifier=*reinterpret_cast<const float*>(base+0x1EC5900);
        input.scale=*reinterpret_cast<const float*>(base+0x17E6E50);
        const auto* melee=reinterpret_cast<const std::byte*>(player)+0x710;
        std::memcpy(&input.intensity,melee+0xA8,sizeof(float));
        std::memcpy(&input.duration,melee+0xAC,sizeof(float));
        const bool sent=shinso::blade::rumble(input,[](float intensity,float duration){
            using Fn=void(*)(std::uint32_t,float,float);
            REL::Relocation<Fn>{REL::Offset(0xC59440)}(1,intensity,duration); // right weapon hand
        });
        spdlog::info("BladeHitRumble qpc={} thread={} token={} stamp={} requested={} settings_unchanged=true",qpc(),GetCurrentThreadId(),token,stamp,sent);
        return sent;
    }catch(...){return false;}
}
// Papyrus runs on VM workers here, even for Process-prefixed non-tasklet natives.
// Post only owned identity; the existing window performs all actor/settings reads.
bool bladeHitRumble(RE::StaticFunctionTag*,std::int32_t token,std::int32_t stamp) noexcept {
    try {
        const auto now=qpc();
        if(!bladeWorldReady.load() || !bladeMailbox.ready() || stamp<=0 || bladeScanStamp(nullptr,token)!=stamp)return false;
        const bool accepted=bladeRumbleMail.post({token,stamp,bladeSeconds(now),now,GetCurrentThreadId()});
        if(accepted)bladeQueue();
        try{spdlog::info("BladeHitRumbleQueued qpc={} thread={} token={} stamp={} accepted={}",now,GetCurrentThreadId(),token,stamp,accepted);}catch(...){}
        return accepted; // admission, not hardware playback confirmation
    }catch(...){return false;}
}
void bladeServeRumble() noexcept {
    try {
        const auto now=qpc();
        const auto request=bladeRumbleMail.take(bladeOnMain(),bladeSeconds(now));
        if(!request)return;
        const bool sent=bladeDeliverRumble(request->token,request->stamp);
        try{spdlog::info("BladeHitRumbleDelivery posted_qpc={} received_qpc={} receipt_latency_ms={} caller_thread={} thread={} token={} stamp={} requested={}",request->qpc,now,1000*bladeSeconds(now-request->qpc),request->thread,GetCurrentThreadId(),request->token,request->stamp,sent);}catch(...){}
    }catch(...){}
}
bool registerBladePapyrus(RE::BSScript::IVirtualMachine* vm) noexcept {
    if(!vm)return false;
    try {
        using Begin=std::int32_t(*)(RE::StaticFunctionTag*,RE::Actor*,RE::TESObjectWEAP*,RE::TESObjectWEAP*,float);
        using Suspend=bool(*)(RE::StaticFunctionTag*,std::int32_t,bool);
        using State=std::int32_t(*)(RE::StaticFunctionTag*,std::int32_t);
        using End=bool(*)(RE::StaticFunctionTag*,std::int32_t);
        vm->RegisterFunction("ProcessBladeBegin","ShinsoNative",static_cast<Begin>(bladeBegin),false);
        using BeginPlanck=std::int32_t(*)(RE::StaticFunctionTag*,RE::Actor*,RE::TESObjectWEAP*,RE::TESObjectWEAP*,float,float,float,float);
        vm->RegisterFunction("ProcessBladeBeginPlanck","ShinsoNative",static_cast<BeginPlanck>(bladeBeginPlanck),false);
        vm->RegisterFunction("ProcessBladeSuspend","ShinsoNative",static_cast<Suspend>(bladeSuspend),false);
        vm->RegisterFunction("ProcessBladeState","ShinsoNative",static_cast<State>(bladeState),false);
        vm->RegisterFunction("ProcessBladeEnd","ShinsoNative",static_cast<End>(bladeEnd),false);
        // Only this pure owned-state getter is tasklet-callable; no actor accesses.
        vm->RegisterFunction("GetBladeScanStamp","ShinsoNative",static_cast<State>(bladeScanStamp),true);
        using Rumble=bool(*)(RE::StaticFunctionTag*,std::int32_t,std::int32_t);
        vm->RegisterFunction("ProcessBladeHitRumble","ShinsoNative",static_cast<Rumble>(bladeHitRumble),false);
        return true;
    }catch(...){return false;}
}
