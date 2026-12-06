#pragma once
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>

namespace shinso::shikai {
inline constexpr float force=15.f, radius=250.f;
struct Angles {float x,z;};
inline Angles angles(float dx,float dy,float dz) noexcept {
    return {-std::asin(std::clamp(dz,-1.f,1.f)),std::atan2(dx,dy)};
}
struct Contact { bool blocking=false, claimed=false; };
// Production metadata only: no engine pointers, callbacks or calls under lock.
class Claims {
    std::mutex mutex_;
    std::map<std::uint32_t,Contact> contacts_;
    bool valid_=true;
public:
    std::optional<Contact> snapshot(std::uint32_t target,bool blocking) {
        std::lock_guard lock(mutex_);
        if(!valid_ || !target)return {};
        return contacts_.try_emplace(target,Contact{blocking,false}).first->second;
    }
    bool claim(std::uint32_t target) {
        std::lock_guard lock(mutex_);
        const auto it=contacts_.find(target);
        if(!valid_ || it==contacts_.end() || it->second.claimed)return false;
        it->second.claimed=true;return true;
    }
    bool valid() {std::lock_guard lock(mutex_);return valid_;}
    void invalidate() {std::lock_guard lock(mutex_);valid_=false;contacts_.clear();}
};
inline bool launchable(float health,std::uint16_t level,bool blocking) noexcept {
    return std::isfinite(health) && health>=0 && health<(blocking?400.f:800.f) && level<(blocking?40:80);
}
inline bool inside(float x,float y,float z) noexcept {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && x*x+y*y+z*z<=radius*radius;
}
template<class Effect,class Previous,class Verify>
void created(Effect* effect,Previous previous,bool halve,bool& observed,Verify verify) {
    previous(effect);
    if(effect && verify(effect)){if(halve)effect->magnitude*=.5f;observed=true;}
}
template<class Effect,class Previous>
void created(Effect* effect,Previous previous,bool halve,bool& observed) {
    created(effect,previous,halve,observed,[](auto*){return true;});
}
template<class Original,class React>
bool applyOnce(Original original,const bool& createdEffect,React react,bool acceptedRefresh=false) {
    const bool accepted=original();
    if(accepted && (createdEffect || acceptedRefresh))react();
    return accepted;
}
// Set even for a foreign nested projectile so it cannot inherit the outer cast.
template<class T> class Scope {
    T*& slot_;T* previous_;
public:
    Scope(T*& slot,T* value) noexcept:slot_(slot),previous_(slot){slot_=value;}
    ~Scope(){slot_=previous_;}
    Scope(const Scope&)=delete;
};
} // namespace shinso::shikai
