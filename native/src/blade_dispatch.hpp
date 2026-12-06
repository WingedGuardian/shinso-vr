#pragma once
#include "blade_controller.hpp"

namespace shinso::blade {
enum class Dispatch { stale, gameThread, retry, timedOut };
// SKSEVR drains its shared queue from both Main::Update and a worker helper.
// Never learn affinity from whichever consumer happens to win that queue.
// The watchdog, outside the consumer, retries a skipped task; no recursive post.
class DispatchGate {
    std::mutex mutex_;
    Key waiting_{};
    double since_=0;
public:
    Dispatch select(Key task,Key current,std::uint32_t caller,std::uint32_t loadMain,
                    std::uint32_t engineMain,double now) noexcept {
        std::lock_guard lock(mutex_);
        if(!task.token || task.token!=current.token || task.epoch!=current.epoch)return Dispatch::stale;
        if(caller && loadMain && caller==loadMain && engineMain==loadMain) {
            waiting_={};return Dispatch::gameThread;
        }
        if(waiting_.token!=task.token || waiting_.epoch!=task.epoch) {
            waiting_=task;since_=now;
        }
        return now-since_>=2?Dispatch::timedOut:Dispatch::retry;
    }
};
inline const char* dispatchName(Dispatch d) noexcept {
    switch(d){case Dispatch::stale:return "stale";case Dispatch::gameThread:return "game_thread";
        case Dispatch::retry:return "worker_skip_watchdog_retry";case Dispatch::timedOut:return "dispatch_timeout_no_actor_writes";}
    return "unknown";
}
} // namespace shinso::blade
