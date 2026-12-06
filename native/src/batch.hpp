#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace shinso {
enum class Reason : std::uint8_t {
    pending, dispatched, none, source, duplicate, dead, unloaded, nonHigh, noProcess
};
inline bool validForce(float force) noexcept { return std::isfinite(force) && force > 0.f; }
inline bool validOrigin(float x, float y, float z) noexcept {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
}

// Shared by production and offline fixtures. No owned queue, retry or recovery.
template<class Actor, class Source, class Dispatch, class Record>
std::int32_t issueBatch(Source* source, std::span<Actor* const> targets,
                       Dispatch dispatch, Record record) {
    std::int32_t issued = 0;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto* actor = targets[i];
        Reason result = Reason::pending;
        if (!actor) result = Reason::none;
        else if (static_cast<Source*>(actor) == source) result = Reason::source;
        else {
            for (std::size_t j = 0; j < i; ++j)
                if (targets[j] == actor) { result = Reason::duplicate; break; }
            if (result == Reason::pending) result = dispatch(actor, i);
        }
        if (result == Reason::dispatched) ++issued;
        record(i, result, issued);
    }
    return issued;
}
} // namespace shinso
