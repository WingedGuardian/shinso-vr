#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace shinso::buto {
enum class Reason {
    pending, none, caster, player, duplicate, deleted, dead, unloaded, invalidPosition,
    outside, invalidHealth, hit, hitKnock, lethalDeferred, taken, contactCleanup
};
inline const char* name(Reason r) noexcept {
    constexpr const char* names[]{"pending", "none", "caster", "player", "duplicate", "deleted",
        "dead", "unloaded", "invalid-position", "outside", "invalid-health", "hit", "hit-knock",
        "lethal-deferred", "taken", "contact-cleanup"};
    return names[static_cast<unsigned>(r)];
}
struct Lane {
    float ox, oy, oz, dx, dy, dz, range, halfWidth;
    bool valid() const noexcept {
        const float norm = dx*dx + dy*dy + dz*dz;
        return std::isfinite(ox) && std::isfinite(oy) && std::isfinite(oz) &&
            std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz) &&
            std::isfinite(range) && range >= 0 && std::isfinite(halfWidth) && halfWidth >= 0 &&
            std::isfinite(halfWidth*halfWidth) && std::isfinite(norm) && std::abs(norm - 1.f) <= .001f;
    }
    // Deliberately float operations, unnormalized caller direction, and the same
    // strict/inclusive comparisons as the installed Papyrus cylinder test.
    bool contains(float x, float y, float z, float& fwd, float& perpSq) const noexcept {
        const float vx=x-ox, vy=y-oy, vz=z-oz;
        fwd=vx*dx + vy*dy + vz*dz;
        perpSq=(vx*vx + vy*vy + vz*vz) - fwd*fwd;
        return std::isfinite(fwd) && std::isfinite(perpSq) &&
            fwd > 0.f && fwd <= range && perpSq <= halfWidth*halfWidth;
    }
};
template<class Row> void order(std::vector<Row>& rows) {
    std::stable_sort(rows.begin(),rows.end(),[](const Row& a,const Row& b) {
        const bool ap=a.reason==Reason::pending, bp=b.reason==Reason::pending;
        return ap!=bp ? ap : (ap && a.fwd<b.fwd);
    });
}
} // namespace shinso::buto
