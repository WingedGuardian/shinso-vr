#pragma once
#include <algorithm>
#include <cmath>

namespace shinso::buto {
enum class Tier { fodder=1, fighter, elite, unbreakable };
inline Tier classify(float maximumHealth, unsigned level, bool giant, bool centurion, bool dragon) noexcept {
    if(dragon || maximumHealth>=3000.f || level>=100)return Tier::unbreakable;
    if(giant || centurion || maximumHealth>=1200.f || level>=80)return Tier::elite;
    if(maximumHealth>=400.f || level>=30)return Tier::fighter;
    return Tier::fodder;
}
enum class Posture { standing, gettingUp, down };
enum class Reaction { none, knock, heavyStagger, regularStagger, shieldRecoil };
inline const char* reactionName(Reaction action) noexcept {
    switch(action) {
    case Reaction::none:return "none";
    case Reaction::knock:return "knock";
    case Reaction::heavyStagger:return "heavy-stagger";
    case Reaction::regularStagger:return "regular-stagger";
    case Reaction::shieldRecoil:return "shield-recoil";
    }
    return "unknown";
}
struct Contact {
    double firstInLane=0, lastKnock=0, standingSince=0, lastReaction=0;
    bool hasKnocked=false, hasStandingSince=false, heavyStaggerDone=false;
    bool wasBlocking=false, hasReaction=false, cueAttempted=false, blockStarted=false, cuePending=false;
};
struct Decision {
    Reaction reaction=Reaction::none;
    bool blocking=false, guardBreak=false;
    float damage=0, staminaDrain=0;
};
inline Decision decide(Contact& state, Tier tier, Posture posture, double now,
                       bool rawBlocking, float stamina, float suppliedDamage, bool knockEnabled) noexcept {
    Decision out;
    if(posture==Posture::standing) {
        if(!state.hasStandingSince){state.standingSince=now;state.hasStandingSince=true;}
    } else state.hasStandingSince=false;
    out.blocking=tier!=Tier::fodder && rawBlocking && stamina>0;
    out.guardBreak=tier!=Tier::fodder && state.wasBlocking && !out.blocking;
    state.wasBlocking=out.blocking;
    out.damage=out.blocking?suppliedDamage*.5f:suppliedDamage;
    out.staminaDrain=out.blocking?suppliedDamage*.5f:0.f;
    if(posture==Posture::down)return out;
    if(tier==Tier::elite || tier==Tier::unbreakable) {
        if(out.blocking) {
            if(!state.hasReaction || now-state.lastReaction>=1.5)out.reaction=Reaction::shieldRecoil;
            return out;
        }
        if(tier==Tier::unbreakable || now-state.firstInLane<1.5) {
            if(out.guardBreak || !state.heavyStaggerDone)out.reaction=Reaction::heavyStagger;
            else if(tier==Tier::unbreakable && (!state.hasReaction || now-state.lastReaction>=1.5))
                out.reaction=Reaction::regularStagger;
            return out;
        }
    }
    if(!knockEnabled || out.blocking)return out;
    if(tier==Tier::fodder){out.reaction=Reaction::knock;return out;}
    // Elite's grace is handled above, including heavy guard breaks. After grace,
    // a broken guard outranks the standing gate. A down actor is never re-knocked.
    if(out.guardBreak){out.reaction=Reaction::knock;return out;}
    if(!state.hasKnocked){out.reaction=Reaction::knock;return out;}
    const double gate=tier==Tier::fighter?.5:1.5;
    if(posture==Posture::standing && state.hasStandingSince && now-state.standingSince>=gate)
        out.reaction=Reaction::knock;
    return out;
}
inline void dispatched(Contact& state, Reaction action, double now) noexcept {
    if(action==Reaction::none)return;
    state.lastReaction=now;state.hasReaction=true;
    if(action==Reaction::heavyStagger)state.heavyStaggerDone=true;
    if(action==Reaction::knock) {
        state.lastKnock=now;state.hasKnocked=true;
        // A subsequent knock requires newly observed continuous standing time.
        state.hasStandingSince=false;
    }
}
inline bool facesCaster(float targetX,float targetY,float yaw,float casterX,float casterY) noexcept {
    const float x=casterX-targetX,y=casterY-targetY;
    const float length=std::sqrt(x*x+y*y);
    return std::isfinite(length) && std::isfinite(yaw) && length>0 &&
        (x*std::sin(yaw)+y*std::cos(yaw))>=length*.5f;
}
} // namespace shinso::buto
