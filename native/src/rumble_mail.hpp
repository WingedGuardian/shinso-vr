#pragma once
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
namespace shinso::blade {
struct RumbleRequest {std::int32_t token=0,stamp=0;double seconds=0;std::int64_t qpc=0;std::uint32_t thread=0;};
// One cosmetic request, consumed through the already qualified blade window.
// Coalesce a burst; never replay expired feedback or call the engine here.
class RumbleMail {
    std::mutex mutex_;std::optional<RumbleRequest> request_;
public:
    bool post(RumbleRequest r) {
        if(r.token<=0 || r.stamp<=0 || !std::isfinite(r.seconds))return false;
        std::lock_guard lock(mutex_);
        if(request_ && (r.stamp<request_->stamp || (r.stamp==request_->stamp && r.seconds<request_->seconds)))return false;
        request_=r;return true;
    }
    std::optional<RumbleRequest> take(bool onMain,double now) {
        if(!onMain)return std::nullopt;
        std::lock_guard lock(mutex_);auto r=request_;request_.reset();
        if(!r || !std::isfinite(now) || now<r->seconds || now-r->seconds>.25)return std::nullopt;
        return r;
    }
    void clear(){std::lock_guard lock(mutex_);request_.reset();}
};
}
