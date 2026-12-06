#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace shinso::registry {
enum class Reason {
    pending, registered, none, source, duplicate, unresolved, deleted, invalidPosition,
    outsideRadius, unloaded, awakened, ignored, unignored, pushed, releasedDead,
    releasedUnloaded, releasedNonHigh, releasedNoProcess, releasedNoPush,
    alarmed, inCombat, dead
};
inline const char* name(Reason r) noexcept {
    constexpr const char* names[]{"pending", "registered", "none", "source", "skipped-dup",
        "unresolved", "deleted", "invalid-position", "outside-radius", "unloaded", "awakened",
        "ignored", "unignored", "pushed", "skipped-dead", "released-unloaded",
        "released-nonHigh", "released-noProcess", "released-noPush", "alarmed", "in-combat", "dead"};
    return names[static_cast<unsigned>(r)];
}
inline bool inRadius(double distance, double radius) noexcept {
    return std::isfinite(distance) && std::isfinite(radius) && radius >= 0 && distance <= radius;
}
template<class Handle> struct Registry {
    std::vector<Handle> active, last;
    std::int64_t registeredAt = 0;
    bool activeIgnored = false, lastIgnored = false;
    bool recentPending(std::int64_t now, std::int64_t frequency) const noexcept {
        return !active.empty() && frequency > 0 && now >= registeredAt &&
            static_cast<double>(now - registeredAt) / static_cast<double>(frequency) < 3.0;
    }
    void replace(std::vector<Handle> next, std::int64_t now) noexcept {
        active.swap(next); registeredAt = now; activeIgnored = false;
    }
    // No allocation after side effects start; keep a cleanup/alarms copy even on partial failure.
    void beginRelease() noexcept {
        last = std::move(active); active.clear(); lastIgnored = activeIgnored; activeIgnored = false;
    }
    void clear() noexcept {
        active.clear(); last.clear(); registeredAt = 0; activeIgnored = false; lastIgnored = false;
    }
    const std::vector<Handle>& forIgnore() const noexcept { return active.empty() ? last : active; }
    bool& ignored() noexcept { return active.empty() ? lastIgnored : activeIgnored; }
};
// A fixed QPC window; no timer/task/hook is needed. The next call drains a completed
// window, and lifecycle callbacks drain the tail. Caller supplies synchronization.
struct NoopWindow {
    std::int64_t window = -1, first = 0, last = 0;
    std::uint32_t pending = 0, ignored = 0, empty = 0;
    bool hasCounts() const noexcept { return pending || ignored || empty; }
    static std::int64_t bucket(std::int64_t now, std::int64_t frequency) noexcept {
        return frequency > 0 ? now / std::max<std::int64_t>(1, frequency / 10) : 0;
    }
    void add(unsigned kind, std::int64_t now, std::int64_t frequency) noexcept {
        if (!hasCounts()) { window = bucket(now, frequency); first = now; }
        last = now;
        if (kind == 1) ++pending; else if (kind == 2) ++ignored; else ++empty;
    }
    bool ready(std::int64_t now, std::int64_t frequency) const noexcept {
        return hasCounts() && window != bucket(now, frequency);
    }
};
template<class Row> Reason registration(const Row& r, bool nearby, double radius, bool duplicate) noexcept {
    if (!r.present) return Reason::none;
    if (r.source) return Reason::source;
    if (duplicate) return Reason::duplicate;
    if (!r.resolved) return Reason::unresolved;
    if (r.deleted) return Reason::deleted;
    if (nearby && !r.loaded) return Reason::unloaded;
    if (nearby && !std::isfinite(r.distance)) return Reason::invalidPosition;
    if (nearby && !inRadius(r.distance, radius)) return Reason::outsideRadius;
    return Reason::registered;
}
template<class Row> Reason pushReason(const Row& r, bool push) noexcept {
    if (!push) return Reason::releasedNoPush;
    if (r.dead) return Reason::releasedDead;
    if (!r.loaded) return Reason::releasedUnloaded;
    if (!r.high) return Reason::releasedNonHigh;
    if (!r.process) return Reason::releasedNoProcess;
    if (!std::isfinite(r.distance)) return Reason::invalidPosition;
    return Reason::pushed;
}
template<class Row> void nearestFirst(std::vector<Row>& rows) {
    // Stable ties retain process-list/array order. Unknown distances sort last.
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        const bool af = std::isfinite(a.distance), bf = std::isfinite(b.distance);
        return af != bf ? af : (af && a.distance < b.distance);
    });
}
template<class Row, class Wake, class Unpin, class Refresh, class Push>
void release(std::span<Row> rows, bool push, Wake wake, Unpin unpin, Refresh refresh, Push dispatch,
             std::int32_t& count) {
    for (auto& r : rows) {
        if (!r.resolved) { r.reason = Reason::unresolved; continue; }
        refresh(r);
        if (r.deleted) { r.reason = Reason::deleted; continue; }
        if (r.dead) { r.reason = Reason::releasedDead; continue; }
        wake(r); unpin(r); refresh(r);
        r.reason = pushReason(r, push);
        if (r.reason == Reason::pushed) { dispatch(r); ++count; }
    }
}
template<class Row, class Dispatch> void alarm(std::span<Row> rows, Dispatch dispatch, std::int32_t& count) {
    for (auto& r : rows) {
        if (!r.resolved) r.reason = Reason::unresolved;
        else if (r.deleted) r.reason = Reason::deleted;
        else if (r.dead) r.reason = Reason::dead;
        else if (r.combat) r.reason = Reason::inCombat;
        else { dispatch(r); r.reason = Reason::alarmed; ++count; }
    }
}
} // namespace shinso::registry
