#pragma once
#include <array>
#include <string_view>
namespace shinso {
// Disk verbosity only. The gameplay routines and their evidence construction stay intact.
inline bool releaseLogKeep(bool diagnostic,bool warning,std::string_view text) noexcept {
    if(diagnostic || warning)return true;
    // Preserve failures even within an otherwise routine batch/dispatch record.
    constexpr std::array important{"exception", "success=false", "phase_log_failed=true",
        "pending_after=true", "decision=wrong", "decision=worker",
        "status=invalid", "status=failed", "status=fault", "status=partial"};
    for(auto word:important)if(text.find(word)!=text.npos)return true;
    for(auto pos=text.find("cleanup_faults=");pos!=text.npos;pos=text.find("cleanup_faults=",pos+15)) {
        const auto value=text.substr(pos+15);
        if(!value.starts_with("0 ") && !value.starts_with("0\n") && value!="0")return true;
    }
    // A non-ok batch status is useful regardless of its particular spelling.
    for(auto pos=text.find("status=");pos!=text.npos;pos=text.find("status=",pos+7)) {
        const auto value=text.substr(pos+7);
        if(!value.starts_with("ok ") && !value.starts_with("ok\n") && value!="ok")return true;
    }
    constexpr std::array verbose{"BladeServiceEntry ", "BladeTriggerEdge ",
        "BladeHitRumble ", "BladeHitRumbleQueued ", "BladeHitRumbleDelivery ",
        "ProcessButoBlood ", "ProcessButoPulse ", "ProcessButoPulseOwed ",
        "ProcessButoTick ", "ProcessButoTakeLethal ", "ButoLaneBlood ",
        "RegisteredNoops ", "ShikaiNearby ", "ShikaiImpacts "};
    for(auto prefix:verbose)if(text.starts_with(prefix))return false;
    return true;
}
}
