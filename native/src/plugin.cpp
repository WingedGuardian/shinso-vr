#include <SKSE/Impl/PCH.h>
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/base_sink.h>
#include "release_log.hpp"
#include "shikai_core.hpp"
#include "batch.hpp"
#include "planck_interface.hpp"
#include "planck_protocol.hpp"
#include "registry.hpp"
#include "buto_core.hpp"
#include "buto_policy.hpp"

// SDK declares but does not define this empty eight-byte borrowed interface.
namespace RE {MagicTarget::IPostCreationModification::~IPostCreationModification() = default;}

namespace {
using PlanckInterface = shinso::api::planck::IPlanckInterface001;
static_assert(sizeof(PlanckInterface) == sizeof(void*));
static_assert(sizeof(shinso::api::planck::PlanckHitData) == 0x30);
std::atomic<PlanckInterface*> planck{nullptr};
// GetSettingDouble/SetSettingDouble were appended to the interface in PLANCK 0.8.0 (build 80000).
std::atomic<std::uint32_t> planckBuild{0};
struct TargetRecord {
    std::uint32_t form = 0;
    shinso::Reason reason = shinso::Reason::pending;
    std::int64_t begin = 0, end = 0;
};
std::int64_t qpc() noexcept {
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
const char* reasonName(shinso::Reason reason) noexcept {
    constexpr const char* names[]{"pending", "dispatched", "none", "source", "duplicate",
                                "dead", "unloaded", "nonHigh", "noProcess"};
    return names[static_cast<std::size_t>(reason)];
}
class ReleaseLogSink final : public spdlog::sinks::base_sink<std::mutex> {
    std::shared_ptr<spdlog::sinks::basic_file_sink_mt> file_;
    bool diagnostic_;
protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        const std::string_view payload{msg.payload.data(),msg.payload.size()};
        if(shinso::releaseLogKeep(diagnostic_,msg.level>=spdlog::level::warn,payload))file_->log(msg);
    }
    void flush_() override {file_->flush();}
public:
    ReleaseLogSink(const std::string& path,bool diagnostic,bool truncate):
        file_(std::make_shared<spdlog::sinks::basic_file_sink_mt>(path,truncate)),diagnostic_(diagnostic) {
        file_->set_pattern("[%Y-%m-%d %H:%M:%S.%e] %v");
    }
};
bool initLogger() noexcept {
    // Query starts a fresh log for this launch; Load appends to it.
    static bool truncate = true;
    try {
    const auto directory = SKSE::log::log_directory();
    if (!directory) return false;
    // Startup-only logging preference. Never read during gameplay/callbacks.
    const bool diagnostic=GetPrivateProfileIntW(L"Logging",L"bDiagnosticLogging",0,L".\\Data\\SKSE\\Plugins\\ShinsoNative.ini")!=0;
    auto logger = std::make_shared<spdlog::logger>("ShinsoNative",
        std::make_shared<ReleaseLogSink>((*directory / "ShinsoNative.log").string(),diagnostic,truncate));
    truncate = false;
    logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] %v");
    logger->flush_on(spdlog::level::info);
    spdlog::set_default_logger(std::move(logger));
    spdlog::info("Logging diagnostic={} preference=startup_only plugin_info=22",diagnostic);
    return true;
    } catch (...) { return false; }
}
std::int32_t getVersion(RE::StaticFunctionTag*) noexcept { return 4; }

std::int32_t pushBatch(RE::StaticFunctionTag*, RE::TESObjectREFR* source,
                       std::vector<RE::Actor*> targets, float force) noexcept {
    const auto entry = qpc();
    const auto thread = GetCurrentThreadId();
    std::int64_t exit = entry;
    bool queue = false;
    const char* status = "ok";
    std::int32_t dispatched = 0;
    std::vector<TargetRecord> records;
    try {
        if (!source) status = "invalidSource";
        else if (!shinso::validForce(force)) status = "invalidForce";
        else {
            const RE::NiPointer<RE::TESObjectREFR> retainedSource{source};
            const auto origin = retainedSource->GetPosition();
            if (!shinso::validOrigin(origin.x, origin.y, origin.z)) status = "invalidOrigin";
            else {
                // Allocate diagnostics before effects; no allocation/file I/O in the loop.
                records.resize(targets.size());
                queue = RE::TaskQueueInterface::ShouldUseTaskQueue();
                shinso::issueBatch<RE::Actor, RE::TESObjectREFR>(source, targets,
                    [&](RE::Actor* actor, std::size_t i) {
                        const RE::NiPointer<RE::Actor> retained{actor};
                        records[i].form = retained->GetFormID();
                        auto* process = retained->GetActorRuntimeData().currentProcess;
                        // Preserve vanilla's high-process rule, with explicit actor guards.
                        if (retained->IsDead()) return shinso::Reason::dead;
                        if (!retained->Is3DLoaded()) return shinso::Reason::unloaded;
                        if (retained->GetProcessLevel() != RE::PROCESS_TYPE::kHigh) return shinso::Reason::nonHigh;
                        if (!process) return shinso::Reason::noProcess;
                        records[i].begin = qpc();
                        process->KnockExplosion(retained.get(), origin, force);
                        records[i].end = qpc();
                        return shinso::Reason::dispatched;
                    },
                    [&](std::size_t i, shinso::Reason reason, std::int32_t count) noexcept {
                        records[i].reason = reason;
                        dispatched = count;
                    });
            }
        }
        exit = qpc();
    } catch (...) {
        status = "exception_no_replay";
        exit = qpc();
    }
    // Diagnostics cannot change the returned prefix or throw across the VM boundary.
    try {
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);
        std::string detail;
        for (std::size_t i = 0; i < records.size(); ++i) {
            const auto& r = records[i];
            detail += fmt::format(" {}:{:08X}:{}:{}:{}", i, r.form, reasonName(r.reason), r.begin, r.end);
        }
        spdlog::info("PushBatch entry={} exit={} qpc_hz={} thread={} queue_entry={} received={} dispatched={} status={} targets=[{}]",
            entry, exit, frequency.QuadPart, thread, queue, targets.size(), dispatched, status, detail);
    } catch (...) {}
    return dispatched;
}
std::int32_t ignoreBatch(RE::StaticFunctionTag*, std::vector<RE::Actor*> targets,
                         bool ignore) noexcept {
    const auto entry = qpc();
    const auto thread = GetCurrentThreadId();
    std::int32_t dispatched = -1;
    const char* status = "unavailable";
    std::vector<TargetRecord> records;
    try {
        auto* api = planck.load(std::memory_order_acquire);
        if (api) {
            dispatched = 0;
            status = "ok";
            records.resize(targets.size());
            auto* self = static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton());
            dispatched = shinso::issueIgnoreBatch<PlanckInterface, RE::Actor>(api, self, targets, ignore,
                [&](PlanckInterface& targetAPI, RE::Actor* actor, bool add, std::size_t i) {
                    const RE::NiPointer<RE::Actor> retained{actor};
                    records[i].form = retained->GetFormID();
                    records[i].begin = qpc();
                    // No dead/loaded/process guards: removal must work during cleanup.
                    if (add) targetAPI.AddIgnoredActor(retained.get());
                    else targetAPI.RemoveIgnoredActor(retained.get());
                    records[i].end = qpc();
                }, [&](std::size_t i, shinso::Reason reason, std::int32_t count) noexcept {
                    records[i].reason = reason;
                    dispatched = count;
                });
        }
    } catch (...) { status = "exception_no_replay"; }
    const auto exit = qpc();
    try {
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);
        std::string detail;
        for (std::size_t i = 0; i < records.size(); ++i) {
            const auto& r = records[i];
            detail += fmt::format(" {}:{:08X}:{}:{}:{}", i, r.form, reasonName(r.reason), r.begin, r.end);
        }
        spdlog::info("IgnoreBatch entry={} exit={} qpc_hz={} thread={} ignore={} received={} dispatched={} status={} targets=[{}]",
            entry, exit, frequency.QuadPart, thread, ignore, targets.size(), dispatched, status, detail);
    } catch (...) {}
    return dispatched;
}

#include "registered_runtime.hpp"
#include "buto_tick_log.hpp"
#define spdlog ButoLogRoute
#include "buto_runtime.hpp"
#include "blood_runtime.hpp"
#include "buto_owed_runtime.hpp"
#include "lane_blood_runtime.hpp"
#undef spdlog
#include "buto_tick_runtime.hpp"

void messages(SKSE::MessagingInterface::Message* message) noexcept {
    if (!message) return;
    if (message->type == SKSE::MessagingInterface::kPreLoadGame) {
        cleanupRegistry("RegistryPreLoad"); return;
    }
    if (message->type == SKSE::MessagingInterface::kNewGame) {
        cleanupRegistry("RegistryNewGame"); return;
    }
    if (message->type == SKSE::MessagingInterface::kPostLoadGame) {
        clearRegistry("RegistryPostLoad"); return;
    }
    if (message->type != SKSE::MessagingInterface::kPostPostLoad) return;
    try {
        auto* candidate = shinso::requestPlanck<PlanckInterface>(SKSE::GetMessagingInterface());
        const auto build = candidate ? candidate->GetBuildNumber() : 0;
        planckBuild.store(static_cast<std::uint32_t>(build), std::memory_order_release);
        planck.store(candidate, std::memory_order_release);
        spdlog::info("PLANCK receiver={} revision=1 available={} build={}", shinso::planckReceiver,
            candidate != nullptr, build);
    } catch (...) {
        // No optional interface may fail the core plugin or leave a partial pointer.
        planck.store(nullptr, std::memory_order_release);
        planckBuild.store(0, std::memory_order_release);
        try { spdlog::warn("PLANCK handshake failed; IgnoreBatch unavailable, PushBatch remains available"); }
        catch (...) {}
    }
}

void messagesV4(SKSE::MessagingInterface::Message* message) noexcept {
    messages(message); // Preserve the accepted v3.1 listener and its ordering.
    if (!message) return;
    if (message->type == SKSE::MessagingInterface::kPreLoadGame ||
        message->type == SKSE::MessagingInterface::kPostLoadGame ||
        message->type == SKSE::MessagingInterface::kNewGame) clearButo("ButoWorldReset");
}
void revertV4(SKSE::SerializationInterface* api) noexcept {
    revertRegistry(api); // Existing PLANCK cleanup is unchanged.
    clearButo("ButoRevert");
}

#include "blade_runtime.hpp"
#include "shikai_runtime.hpp"

bool registerPapyrus(RE::BSScript::IVirtualMachine* vm) noexcept {
    if (!vm) return false;
    try {
        // This SDK's native-signature traits predate noexcept function types.
        // Convert the pointer type; the actual callbacks remain noexcept.
        using VersionCallback = std::int32_t (*)(RE::StaticFunctionTag*);
        using PushCallback = std::int32_t (*)(RE::StaticFunctionTag*, RE::TESObjectREFR*, std::vector<RE::Actor*>, float);
        using IgnoreCallback = std::int32_t (*)(RE::StaticFunctionTag*, std::vector<RE::Actor*>, bool);
        vm->RegisterFunction("GetVersion", "ShinsoNative", static_cast<VersionCallback>(getVersion), false);
        vm->RegisterFunction("PushBatch", "ShinsoNative", static_cast<PushCallback>(pushBatch), false);
        vm->RegisterFunction("IgnoreBatch", "ShinsoNative", static_cast<IgnoreCallback>(ignoreBatch), false);
        using NearbyCallback = std::int32_t (*)(RE::StaticFunctionTag*, RE::TESObjectREFR*, float);
        using TargetsCallback = std::int32_t (*)(RE::StaticFunctionTag*, std::vector<RE::Actor*>);
        using IgnoreRegisteredCallback = std::int32_t (*)(RE::StaticFunctionTag*, bool);
        using ReleaseCallback = std::int32_t (*)(RE::StaticFunctionTag*, RE::TESObjectREFR*, float, bool);
        using AlarmCallback = std::int32_t (*)(RE::StaticFunctionTag*, RE::TESObjectREFR*);
        vm->RegisterFunction("RegisterNearby", "ShinsoNative", static_cast<NearbyCallback>(registerNearby), false);
        vm->RegisterFunction("RegisterTargets", "ShinsoNative", static_cast<TargetsCallback>(registerTargets), false);
        vm->RegisterFunction("IgnoreRegistered", "ShinsoNative", static_cast<IgnoreRegisteredCallback>(ignoreRegistered), false);
        vm->RegisterFunction("WakeRegistered", "ShinsoNative", static_cast<VersionCallback>(wakeRegistered), false);
        vm->RegisterFunction("ReleaseRegistered", "ShinsoNative", static_cast<ReleaseCallback>(releaseRegistered), false);
        vm->RegisterFunction("AlarmRegistered", "ShinsoNative", static_cast<AlarmCallback>(alarmRegistered), false);
        // Synced spellings alias the unchanged v3.1 implementations.
        vm->RegisterFunction("ProcessAlarmRegistered", "ShinsoNative", static_cast<AlarmCallback>(alarmRegistered), false);
        vm->RegisterFunction("ProcessWakeRegistered", "ShinsoNative", static_cast<VersionCallback>(wakeRegistered), false);
        using ButoCallback = std::vector<RE::Actor*> (*)(RE::StaticFunctionTag*, RE::Actor*,
            float,float,float,float,float,float,float,float,float,float,bool,RE::BGSListForm*,std::int32_t);
        using TakeCallback = std::vector<RE::Actor*> (*)(RE::StaticFunctionTag*);
        vm->RegisterFunction("ProcessButoPulse", "ShinsoNative", static_cast<ButoCallback>(butoPulse), false);
        vm->RegisterFunction("ProcessButoTakeLethal", "ShinsoNative", static_cast<TakeCallback>(butoTakeLethal), false);
        using BloodCallback = std::int32_t (*)(RE::BSScript::IVirtualMachine*, RE::VMStackID, RE::StaticFunctionTag*,
            std::vector<RE::Actor*>, RE::BGSImpactDataSet*, RE::TESSound*, RE::BGSReferenceEffect*, float, std::int32_t);
        vm->RegisterFunction("ProcessButoBlood", "ShinsoNative", static_cast<BloodCallback>(butoBlood), false);
        using OwedCallback = std::vector<RE::Actor*> (*)(RE::StaticFunctionTag*, RE::Actor*,
            float,float,float,float,float,float,float,float,float,float,float,bool,RE::BGSListForm*,std::int32_t);
        vm->RegisterFunction("ProcessButoPulseOwed", "ShinsoNative", static_cast<OwedCallback>(butoPulseOwed), false);
        using TickCallback = std::vector<RE::Actor*> (*)(RE::BSScript::IVirtualMachine*, RE::VMStackID, RE::StaticFunctionTag*,
            RE::Actor*, float,float,float,float,float,float,float,float,float,float,float,bool,RE::BGSListForm*,std::int32_t,
            RE::BGSImpactDataSet*,RE::TESSound*,RE::BGSReferenceEffect*,float,bool,bool);
        vm->RegisterFunction("ProcessButoTick", "ShinsoNative", static_cast<TickCallback>(butoTick), false);
        spdlog::info("registered GetVersion=4 PushBatch IgnoreBatch RegisterNearby RegisterTargets IgnoreRegistered WakeRegistered ReleaseRegistered AlarmRegistered ProcessAlarmRegistered ProcessWakeRegistered ProcessButoPulse ProcessButoTakeLethal ProcessButoBlood ProcessButoPulseOwed ProcessButoTick callableFromTasklets=false");
        return true;
    } catch (...) { return false; }
}
}

extern "C" __declspec(dllexport) constinit SKSE::PluginVersionData SKSEPlugin_Version = [] {
    SKSE::PluginVersionData v;
    v.PluginName("ShinsoNative");
    v.PluginVersion({6, 8, 0, 0});
    v.CompatibleVersions({REL::Version{1, 4, 15, 1}});
    return v;
}();

extern "C" __declspec(dllexport) bool SKSEPlugin_Query(
    const SKSE::QueryInterface* skse, SKSE::PluginInfo* info) noexcept {
    try {
        initLogger(); // logging is optional
        if (!info) return false;
        info->infoVersion = SKSE::PluginInfo::kVersion;
        info->name = "ShinsoNative"; info->version = 22;
        const bool supported = skse && !skse->IsEditor() && skse->RuntimeVersion() == REL::Version{1, 4, 15, 1};
        spdlog::info("Query supported={} required_skse_runtime=1.4.15.1 executable=1.4.15.0", supported);
        return supported;
    } catch (...) { return false; }
}
extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSE::LoadInterface* skse) noexcept {
    bool papyrusRegistered = false;
    try {
        initLogger(); // logging is optional
        if (!skse || skse->IsEditor() || skse->RuntimeVersion() != REL::Version{1, 4, 15, 1}) {
            spdlog::error("Load refused: requires Skyrim VR 1.4.15.0 / SKSEVR runtime 1.4.15.1");
            return false;
        }
        SKSE::Init(skse, SKSE::InitInfo{.log = false, .trampoline = false});
        const auto* papyrus = SKSE::GetPapyrusInterface();
        if (!papyrus) return false;
        papyrusRegistered = papyrus->Register(registerPapyrus,registerBladePapyrus,registerShikaiPapyrus);
        const auto* lifecycle = SKSE::GetSerializationInterface();
        if (!lifecycle) return false;
        lifecycle->SetRevertCallback(shikaiRevert);
        spdlog::info("Load papyrus_callback_registered={} hooks=shikai_vtable_at_data_loaded blade_tasks=coalesced serialized_records=0 revert_only=true", papyrusRegistered);
        const auto* messaging = SKSE::GetMessagingInterface();
        const bool listening = papyrusRegistered && messaging && messaging->RegisterListener(shikaiMessages);
        spdlog::info("PLANCK optional_handshake_listener={}", listening);
        // Start the trigger listener/watchdog only for a plugin SKSE will report as loaded.
        const bool bladeReady=papyrusRegistered && listening && bladeInit(skse);
        spdlog::info("Blade optional_listener_available={} existing_gameplay_registered={} serialized_records=0",bladeReady,papyrusRegistered);
        return papyrusRegistered && listening;
    } catch (...) { return false; }
}
