// Included inside plugin.cpp's anonymous namespace. All state is process-memory only.
namespace reg = shinso::registry;
std::mutex registryMutex;
reg::Registry<RE::ActorHandle> registered;
// Successful registry exclusions, retained across list replacement until removed.
// Handles only; protected by registryMutex. Legacy IgnoreBatch remains caller-owned.
std::vector<RE::ActorHandle> planckApplied;
std::mutex noopMutex;
reg::NoopWindow noopWindow;
DWORD noopFirstThread = 0, noopLastThread = 0;
std::int64_t noopFirstEntry = 0;
std::uint32_t noopQueued = 0;
std::int64_t qpcFrequency() noexcept {
    LARGE_INTEGER hz{}; QueryPerformanceFrequency(&hz); return hz.QuadPart;
}
struct RegistryRow {
    RE::ActorHandle handle;
    RE::NiPointer<RE::Actor> actor;
    std::uint32_t form = 0;
    double distance = std::numeric_limits<double>::quiet_NaN();
    bool present = false, source = false, resolved = false, deleted = false;
    bool loaded = false, dead = false, high = false, process = false, combat = false;
    reg::Reason reason = reg::Reason::pending;
};
struct CallLog {
    const char* operation;
    std::int64_t entry = qpc();
    DWORD thread = GetCurrentThreadId();
    bool queue = false;
    const char* status = "ok";
    unsigned noop = 0; // pending registration, already ignored, empty release
    bool drainTail = false;
    std::int32_t count = 0;
    std::vector<RegistryRow> rows;
    explicit CallLog(const char* op) noexcept : operation(op) {
        try { queue = RE::TaskQueueInterface::ShouldUseTaskQueue(); }
        catch (...) { status = "queue_probe_failed"; }
    }
    void finish(bool cleanup = false, std::size_t unresolved = 0) noexcept {
        const auto exit = qpc();
        try {
            LARGE_INTEGER hz{}; QueryPerformanceFrequency(&hz);
            reg::NoopWindow completed;
            DWORD firstThread = 0, lastThread = 0;
            std::int64_t firstEntry = 0;
            std::uint32_t queued = 0;
            {
                std::lock_guard lock(noopMutex);
                if (noopWindow.ready(exit, hz.QuadPart) || drainTail) {
                    completed = noopWindow; firstThread = noopFirstThread;
                    firstEntry = noopFirstEntry;
                    lastThread = noopLastThread; queued = noopQueued;
                    noopWindow = {}; noopQueued = 0;
                }
                if (noop) {
                    if (!noopWindow.hasCounts()) { noopFirstThread = thread; noopFirstEntry = entry; }
                    noopLastThread = thread; noopQueued += queue ? 1U : 0U;
                    noopWindow.add(noop, exit, hz.QuadPart);
                }
            }
            if (completed.hasCounts())
                spdlog::info("RegisteredNoops window={} window_ms=100 entry={} exit={} qpc_hz={} first_thread={} last_thread={} queue_true={} pending_registration={} already_ignored={} empty_release={} total={}",
                    completed.window, firstEntry, completed.last, hz.QuadPart, firstThread, lastThread, queued,
                    completed.pending, completed.ignored, completed.empty,
                    completed.pending + completed.ignored + completed.empty);
            if (noop) return;
            std::string detail;
            for (std::size_t i = 0; i < rows.size(); ++i) {
                const auto& r = rows[i];
                detail += fmt::format(" {}:{:08X}:distance={}:{}", i, r.form, r.distance, reg::name(r.reason));
            }
            if (cleanup)
                spdlog::info("{} entry={} exit={} qpc_hz={} thread={} queue_entry={} received={} count={} removed={} unresolved={} status={} targets=[{}]",
                    operation, entry, exit, hz.QuadPart, thread, queue, rows.size(), count,
                    count < 0 ? 0 : count, unresolved, status, detail);
            else
                spdlog::info("{} entry={} exit={} qpc_hz={} thread={} queue_entry={} received={} count={} status={} targets=[{}]",
                    operation, entry, exit, hz.QuadPart, thread, queue, rows.size(), count, status, detail);
        } catch (...) {}
    }
};
void refresh(RegistryRow& r) {
    if (!r.actor) return;
    r.deleted = r.actor->IsDeleted();
    r.loaded = r.actor->Is3DLoaded();
    r.dead = r.actor->IsDead();
    r.high = r.actor->GetProcessLevel() == RE::PROCESS_TYPE::kHigh;
    r.process = r.actor->GetActorRuntimeData().currentProcess != nullptr;
    r.combat = r.actor->IsInCombat();
}
double distanceTo(RE::Actor* actor, RE::TESObjectREFR* source) {
    if (!actor || !source) return std::numeric_limits<double>::quiet_NaN();
    const auto a = actor->GetPosition(), b = source->GetPosition();
    if (!shinso::validOrigin(a.x, a.y, a.z) || !shinso::validOrigin(b.x, b.y, b.z))
        return std::numeric_limits<double>::quiet_NaN();
    const double x = static_cast<double>(a.x) - b.x, y = static_cast<double>(a.y) - b.y,
                 z = static_cast<double>(a.z) - b.z;
    return std::sqrt(x*x + y*y + z*z);
}
RegistryRow rowFor(RE::ActorHandle handle, RE::TESObjectREFR* source) {
    RegistryRow r; r.handle = handle; r.present = handle.native_handle() != 0;
    r.actor = handle.get(); r.resolved = static_cast<bool>(r.actor);
    if (r.actor) {
        r.form = r.actor->GetFormID(); r.source = r.actor.get() == source;
        r.distance = distanceTo(r.actor.get(), source); refresh(r);
    }
    return r;
}
void resolveRows(CallLog& log, const std::vector<RE::ActorHandle>& handles, RE::TESObjectREFR* source) {
    log.rows.reserve(handles.size());
    for (const auto h : handles) log.rows.push_back(rowFor(h, source));
}
void selectRows(CallLog& log, bool nearby, float radius) {
    std::vector<RE::ActorHandle> next;
    next.reserve(log.rows.size());
    for (auto& r : log.rows) {
        const bool duplicate = std::find(next.begin(), next.end(), r.handle) != next.end();
        r.reason = reg::registration(r, nearby, radius, duplicate);
        if (r.reason == reg::Reason::registered) next.push_back(r.handle);
    }
    log.count = static_cast<std::int32_t>(next.size());
    registered.replace(std::move(next), qpc());
}
std::int32_t registerNearby(RE::StaticFunctionTag*, RE::TESObjectREFR* source, float radius) noexcept {
    CallLog log("RegisterNearby");
    try {
        const RE::NiPointer<RE::TESObjectREFR> retained{source};
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!source) log.status = "invalidSource_registry_unchanged";
        else if (!std::isfinite(radius) || radius < 0) log.status = "invalidRadius_registry_unchanged";
        else if (!shinso::validOrigin(source->GetPosition().x, source->GetPosition().y, source->GetPosition().z))
            log.status = "invalidOrigin_registry_unchanged";
        else if (!lists) log.status = "noProcessLists_registry_unchanged";
        else {
            std::lock_guard lock(registryMutex);
            if (registered.recentPending(qpc(), qpcFrequency())) { log.count = -2; log.noop = 1; }
            else {
                log.rows.reserve(lists->highActorHandles.size() + lists->middleHighActorHandles.size());
                for (const auto h : lists->highActorHandles) log.rows.push_back(rowFor(h, source));
                for (const auto h : lists->middleHighActorHandles) log.rows.push_back(rowFor(h, source));
                selectRows(log, true, radius);
            }
        }
    } catch (...) { log.status = "exception_no_replay"; }
    log.finish(); return log.count;
}
std::int32_t registerTargets(RE::StaticFunctionTag*, std::vector<RE::Actor*> targets) noexcept {
    CallLog log("RegisterTargets");
    try {
        auto* source = RE::PlayerCharacter::GetSingleton();
        std::lock_guard lock(registryMutex);
        log.rows.reserve(targets.size());
        for (auto* a : targets) {
            RegistryRow r;
            if (a) r = rowFor(a->GetHandle(), source);
            // Distinguish a genuinely None argument from an actor without a valid handle.
            r.present = a != nullptr;
            if (a && !r.form) r.form = a->GetFormID();
            log.rows.push_back(std::move(r));
        }
        selectRows(log, false, 0);
    } catch (...) { log.status = "exception_no_replay"; }
    log.finish(); return log.count;
}
std::int32_t ignoreRegistered(RE::StaticFunctionTag*, bool ignore) noexcept {
    CallLog log(ignore ? "IgnoreRegistered(true)" : "IgnoreRegistered(false)");
    try {
        std::lock_guard lock(registryMutex);
        auto* api = planck.load(std::memory_order_acquire);
        if (ignore && registered.ignored()) { log.count = -2; log.noop = 2; }
        else if (!api) { log.count = -1; log.status = "PLANCK_unavailable"; }
        else {
            resolveRows(log, registered.forIgnore(), RE::PlayerCharacter::GetSingleton());
            if (ignore) planckApplied.reserve(planckApplied.size() + log.rows.size());
            for (auto& r : log.rows) {
                if (!r.resolved) { r.reason = reg::Reason::unresolved; continue; }
                // Removal deliberately has no alive/loaded/process guard.
                if (ignore) {
                    api->AddIgnoredActor(r.actor.get());
                    if (std::find(planckApplied.begin(), planckApplied.end(), r.handle) == planckApplied.end())
                        planckApplied.push_back(r.handle);
                } else {
                    api->RemoveIgnoredActor(r.actor.get());
                    std::erase(planckApplied, r.handle);
                }
                r.reason = ignore ? reg::Reason::ignored : reg::Reason::unignored; ++log.count;
            }
            if (!registered.forIgnore().empty()) registered.ignored() = ignore;
        }
    } catch (...) { log.status = "exception_no_replay"; }
    log.finish(); return log.count;
}
std::int32_t wakeRegistered(RE::StaticFunctionTag*) noexcept {
    CallLog log("WakeRegistered");
    try {
        std::lock_guard lock(registryMutex);
        resolveRows(log, registered.active, RE::PlayerCharacter::GetSingleton());
        for (auto& r : log.rows) {
            if (r.resolved) refresh(r);
            if (!r.resolved) r.reason = reg::Reason::unresolved;
            else if (r.deleted) r.reason = reg::Reason::deleted;
            else if (r.dead) r.reason = reg::Reason::releasedDead;
            else { r.actor->EnableAI(true); r.reason = reg::Reason::awakened; ++log.count; }
        }
    } catch (...) { log.status = "exception_no_replay"; }
    log.finish(); return log.count;
}
std::int32_t releaseRegistered(RE::StaticFunctionTag*, RE::TESObjectREFR* source, float force, bool push) noexcept {
    CallLog log("ReleaseRegistered");
    try {
        const RE::NiPointer<RE::TESObjectREFR> retained{source};
        const auto origin = source ? source->GetPosition() : RE::NiPoint3{};
        if (push && (!source || !shinso::validOrigin(origin.x, origin.y, origin.z)))
            log.status = "invalidSource_registry_unchanged";
        else if (push && !shinso::validForce(force)) log.status = "invalidForce_registry_unchanged";
        else {
            std::lock_guard lock(registryMutex);
            if (registered.active.empty()) { log.noop = 3; }
            else {
                resolveRows(log, registered.active, source);
                reg::nearestFirst(log.rows);
                using Root = void (*)(RE::Actor*, bool);
                // Match vr_operations.cpp: the StopMovement call is for true ONLY.
                // Resolve before clearing the active list or applying any effects.
                const REL::Relocation<Root> unpin{REL::ID(36490)};
                registered.beginRelease();
                reg::release<RegistryRow>(log.rows, push,
                    [](RegistryRow& r) { r.actor->EnableAI(true); },
                    [&](RegistryRow& r) { unpin(r.actor.get(), false); },
                    [](RegistryRow& r) { refresh(r); },
                    [&](RegistryRow& r) { r.actor->GetActorRuntimeData().currentProcess->KnockExplosion(r.actor.get(), origin, force); },
                    log.count);
            }
        }
    } catch (...) { log.status = "exception_no_replay"; }
    log.finish(); return log.count;
}
std::int32_t alarmRegistered(RE::StaticFunctionTag*, RE::TESObjectREFR* source) noexcept {
    CallLog log("AlarmRegistered");
    try {
        const RE::NiPointer<RE::TESObjectREFR> retained{source};
        auto* caster = source ? source->As<RE::Actor>() : nullptr;
        if (!caster || caster->IsDeleted() || caster->IsDead()) log.status = "invalidActorSource";
        else {
            std::lock_guard lock(registryMutex);
            resolveRows(log, registered.last, source);
            using Alarm = void (*)(void*, std::uint32_t, RE::Actor*);
            const REL::Relocation<Alarm> alarm{REL::Offset(0x986530)};
            reg::alarm<RegistryRow>(log.rows, [&](RegistryRow& r) {
                alarm(nullptr, 0, r.actor.get());
                if (!r.actor->IsDead() && !caster->IsDead()) r.actor->StartCombat(caster);
            }, log.count);
        }
    } catch (...) { log.status = "exception_no_replay"; }
    log.finish(); return log.count;
}
void clearRegistry(const char* reason) noexcept {
    CallLog log(reason);
    log.drainTail = true;
    try {
        std::lock_guard lock(registryMutex);
        log.count = static_cast<std::int32_t>(registered.active.size() + registered.last.size());
        registered.clear();
    } catch (...) { log.status = "exception"; }
    log.finish();
}
std::int32_t cleanupRegistry(const char* reason) noexcept {
    CallLog log(reason);
    log.drainTail = true;
    std::size_t unresolved = 0;
    try {
        std::lock_guard lock(registryMutex);
        // Consume the ledger once, before any engine/API calls. Later lifecycle
        // callbacks must not replay it, including after a partial C++ failure.
        auto applied = std::move(planckApplied);
        planckApplied.clear();
        try {
            log.rows.reserve(applied.size());
            for (const auto handle : applied) {
                RegistryRow r; r.handle = handle; r.actor = handle.get();
                r.resolved = static_cast<bool>(r.actor);
                if (r.actor) r.form = r.actor->GetFormID();
                log.rows.push_back(std::move(r));
            }
            // Lifecycle removal needs no position, AI/process or 3D queries.
            auto* api = planck.load(std::memory_order_acquire);
            if (!api) { log.count = -1; log.status = "PLANCK_unavailable"; }
            for (auto& r : log.rows) {
                if (!r.resolved) { r.reason = reg::Reason::unresolved; ++unresolved; continue; }
                if (!api) continue;
                // PLANCK removes a set key; no wake, unpin, health or 3D guard.
                api->RemoveIgnoredActor(r.actor.get());
                r.reason = reg::Reason::unignored; ++log.count;
            }
        } catch (...) { log.status = "exception_no_replay"; }
        registered.clear();
    } catch (...) { log.status = "exception"; }
    log.finish(true, unresolved);
    return log.count;
}
void revertRegistry(SKSE::SerializationInterface*) noexcept { cleanupRegistry("RegistryRevert"); }
