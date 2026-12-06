#pragma once
#include <cmath>
#include <initializer_list>
namespace shinso::blade {
struct RumbleInput {bool enabled=false,motion=false;float intensityModifier=0,durationModifier=0,scale=0,intensity=0,duration=0;};
template<class Send> bool rumble(const RumbleInput& v,Send send) {
    // Conservative extra opt-out checks. Do not amplify, enable, or rewrite any
    // user setting. Normal positive VR modifiers belong to the generic rumble
    // route, not PLANCK's melee route; use the current per-hand melee values.
    if(!v.enabled || !v.motion)return false;
    for(float x:{v.intensityModifier,v.durationModifier,v.scale,v.intensity,v.duration})
        if(!std::isfinite(x) || x<=0)return false;
    send(v.intensity>1?1:v.intensity,v.duration);return true;
}
}
