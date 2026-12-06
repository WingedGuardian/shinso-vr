#pragma once
#include <cmath>
#include <cstdint>

namespace shinso::blade {
// HIGGS keeps a newly created weapon collision disabled for
// handWeaponCollisionEnableDelay seconds (hand.cpp compares it every frame).
// Every extend equips a new weapon, so while extended the gate lowers it to
// HIGGS's own default (0.1 s; never above the player's value) and restores the
// player's value on retract/release. Not 0: the delay lets new collision settle
// into place before it can shove anything. Optional: a failure here
// never blocks the blade. Caller serializes through Controller::mutex_.
// Requires HIGGS 1.10.4+ (char* GetSettingDouble/SetSettingDouble).
template<class API> class HiggsDelayGate {
    API* api_=nullptr;
    double baseline_=0;
    bool dirty_=false;
    static constexpr const char* name_="handWeaponCollisionEnableDelay";
public:
    static constexpr std::uint32_t minBuild=1100400;
    static constexpr double openDelay=0.1;   // HIGGS config.h default
    bool pending()const noexcept{return dirty_;}
    bool active()const noexcept{return api_!=nullptr;}
    double baseline()const noexcept{return baseline_;}
    bool restore() noexcept {
        if(dirty_)try{if(api_ && api_->SetSettingDouble(name_,baseline_))dirty_=false;}catch(...){}
        return !dirty_;
    }
    // Reads the live value as the baseline only when nothing of ours is
    // outstanding; a failed earlier restore keeps its original baseline.
    bool configure(API* api) noexcept {
        if(!restore())return false;
        api_=nullptr;
        if(!api)return true;
        double value=0;
        try{if(!api->GetSettingDouble(name_,value))return true;}catch(...){return true;}
        if(!std::isfinite(value) || value<0)return true;
        api_=api;baseline_=value;return true;
    }
    bool apply(bool open) noexcept {
        if(!open)return restore();
        if(!api_)return true;
        const bool wasDirty=dirty_;
        dirty_=true;
        try {
            if(api_->SetSettingDouble(name_,baseline_<openDelay?baseline_:openDelay))return true;
            // A refused write changed nothing; only a throw may have written.
            dirty_=wasDirty;
        }catch(...){restore();}
        return false;
    }
};
}
