#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace shinso::blade {
// Caller serializes through Controller::mutex_. Never reads runtime settings or
// the INI. Baselines are supplied once by the activation's Papyrus INI reader.
template<class API> class PlanckGate {
    API* api_=nullptr;
    std::array<double,3> baseline_{};
    std::uint8_t dirty_=0;
    static constexpr std::array<const char*,3> names_{
        "hitSwingSpeedThreshold","hitStabSpeedThreshold","hitRequiredHandSpeedRoomspace"};
public:
    static bool valid(const std::array<double,3>& values) noexcept {
        for(auto v:values)if(!std::isfinite(v)||v<0)return false;
        return true;
    }
    std::uint8_t pending()const noexcept{return dirty_;}
    bool restore() noexcept {
        // Retain each failed setting separately, including a setter that throws
        // after writing. Later cleanup/admission may retry; never lose its baseline.
        for(std::size_t i=0;i<3;++i)if(dirty_&(1u<<i)) {
            try{if(api_ && api_->SetSettingDouble(names_[i],baseline_[i]))
                dirty_&=static_cast<std::uint8_t>(~(1u<<i));}catch(...){}
        }
        return dirty_==0;
    }
    bool configure(API* api,const std::array<double,3>& values) noexcept {
        if(!api || !valid(values) || !restore())return false;
        api_=api;baseline_=values;return true;
    }
    bool apply(bool open) noexcept {
        if(!open)return restore();
        if(!api_)return false;
        bool ok=true;
        for(std::size_t i=0;i<3;++i) {
            dirty_|=static_cast<std::uint8_t>(1u<<i);
            try{if(!api_->SetSettingDouble(names_[i],0.0))ok=false;}catch(...){ok=false;}
        }
        if(!ok)restore();
        return ok;
    }
};
}
