#pragma once
#include <atomic>
#include <array>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>

namespace shinso::blade {
enum class Form {other,base,extended};
enum Bits : std::int32_t {active=1,requestedExtended=2,pending=4,suspended=8,rawPressed=16,ending=32,fault=64,baseObserved=128,releaseRequired=256,extendedObserved=512};
struct Key {std::int32_t token=0;std::uint64_t epoch=0;std::uint32_t device=0xffffffff;};
struct Input {bool down=false;double seen=0;std::int64_t edgeQpc=0;std::uint32_t edgeThread=0;std::uint64_t releases=0;};
struct EdgeRecord {Key key;Input input;};
struct Observation {
    bool onMain=false,valid=false,alive=false,menu=false,connected=false;
    Form equipped=Form::other;std::uint32_t device=0xffffffff;
    std::uintptr_t node=0,body=0;std::int64_t qpc=0;std::uint32_t equippedId=0;
};
struct TransitionLog {
    std::int32_t token=0;std::uint64_t epoch=0,serial=0;
    bool extend=false,eventAttempted=false,eventSent=false;Input input;
    std::int64_t service=0,request=0,returned=0,readback=0,nodeQpc=0,bodyQpc=0;
    std::uint32_t serviceThread=0;std::uintptr_t node=0,body=0;
    std::uint32_t requestedForm=0,returnForm=0,readbackForm=0;
    const char* status="pending";
};
// Engine-independent controller, used by production and the fake-engine fixtures.
// Engine::observe/equip/event run only in service, never in sample().
template<class Engine> class Controller {
    Engine& engine_;mutable std::mutex mutex_,inputMutex_;
    std::atomic<std::int32_t> publishedToken_{0};std::atomic<std::uint64_t> publishedEpoch_{0};std::atomic<std::uint32_t> publishedDevice_{0xffffffff};
    std::uint64_t latchRelease_=0;
    std::array<EdgeRecord,32> edges_{};std::size_t edgeCount_=0;std::uint64_t lostEdges_=0;
    void drainEdges()noexcept {
        std::array<EdgeRecord,32> copy{};std::size_t count=0;std::uint64_t lost=0;
        {std::lock_guard lock(inputMutex_);copy=edges_;count=edgeCount_;lost=lostEdges_;edgeCount_=0;lostEdges_=0;}
        for(std::size_t i=0;i<count;++i){try{engine_.logEdge(copy[i],lost);}catch(...){}}
    }
    Input inputSnapshot()const {std::lock_guard lock(inputMutex_);return input_;}
    void bumpEpoch()noexcept{++epoch_;publishedEpoch_.store(epoch_);}
    typename Engine::Resources resources_{};
    std::int32_t nextToken_=0,token_=0,lastToken_=0,closedState_=-1;
    std::uint64_t epoch_=0,serial_=0;
    // Cosmetic/scan identity only. Never resets or drives equip/input state.
    std::int32_t scanCounter_=0,scanToken_=0;
    std::uint64_t scanEpoch_=0,scanSerial_=0,scanReleases_=0;
    bool running_=false,suspended_=false,ending_=false,fault_=false,latch_=false;
    bool requested_=false,haveRequest_=false,eventOwed_=false;
    double started_=0,lastRequest_=-1,debounce_=.25;
    Input input_;Observation observed_;
    std::optional<TransitionLog> transition_;
    double transitionAt_=0;
    void finish(const char* status) noexcept {
        if(!transition_)return;
        transition_->status=status;
        try{engine_.log(*transition_);}catch(...){}
        transition_.reset();
    }
    bool desire(const Input& input)const noexcept{return input.down && !suspended_ && !ending_ && !latch_ && !fault_;}
    bool releaseSettings() noexcept {
        if constexpr(requires { engine_.releaseSettings(); }) {
            try{return engine_.releaseSettings();}catch(...){return false;}
        }
        return true;
    }
    void fail(const char* status) noexcept {
        releaseSettings();
        try{engine_.logStatus(token_,epoch_,status);}catch(...){}
        fault_=ending_=true;finish(status);lastToken_=token_;closedState_=-2;
        running_=false;bumpEpoch();publishedToken_.store(0);resources_={};
    }
public:
    explicit Controller(Engine& engine):engine_(engine){}
    std::int32_t begin(typename Engine::Resources resources,double now,float debounce) {
        std::lock_guard lock(mutex_);
        if(running_ || nextToken_>=0xffffff || !resources.valid() || !std::isfinite(now) || !std::isfinite(debounce) || debounce<0 || debounce>5)return -1;
        if constexpr(requires { engine_.admit(resources); }) {
            if(!engine_.admit(resources))return -1;
        }
        resources_=std::move(resources);token_=++nextToken_;bumpEpoch();serial_=0;
        running_=true;suspended_=ending_=fault_=latch_=requested_=haveRequest_=eventOwed_=false;
        started_=now;lastRequest_=now-debounce;debounce_=debounce;{std::lock_guard inputLock(inputMutex_);input_={};edgeCount_=0;lostEdges_=0;}observed_={};transition_.reset();latchRelease_=0;publishedDevice_.store(0xffffffff);publishedToken_.store(token_);return token_;
    }
    Key key()const noexcept {return {publishedToken_.load(),publishedEpoch_.load(),publishedDevice_.load()};}
    bool sample(Key key,bool down,double now,std::int64_t edgeQpc,std::uint32_t thread) noexcept {
        std::lock_guard lock(inputMutex_);
        if(!key.token || key.token!=publishedToken_.load() || key.epoch!=publishedEpoch_.load() || !std::isfinite(now) || now<input_.seen)return false;
        const bool changed=down!=input_.down;input_.down=down;input_.seen=now;
        if(changed){input_.edgeQpc=edgeQpc;input_.edgeThread=thread;}
        if(!down)++input_.releases;
        if(changed){if(edgeCount_<edges_.size())edges_[edgeCount_++]={key,input_};else ++lostEdges_;}
        return changed;
    }
    bool suspend(std::int32_t token,bool value) noexcept {
        std::lock_guard lock(mutex_);
        if(!running_ || token!=token_ || ending_)return false;
        if(suspended_!=value){suspended_=value;bumpEpoch();}
        if(value && !releaseSettings()){fail("planck_suspend_restore_failed");return false;}
        return true;
    }
    bool end(std::int32_t token) noexcept {
        std::lock_guard lock(mutex_);
        if(!running_)return token==lastToken_ && releaseSettings();
        if(token!=token_)return false;
        if(!ending_){ending_=true;bumpEpoch();}
        return releaseSettings();
    }
    // No actor writes on world messages/revert: the engine is replacing that
    // world. Invalidate tasks immediately; Papyrus reconciles the loaded forms.
    void worldReset() noexcept {
        std::lock_guard lock(mutex_);bumpEpoch();publishedToken_.store(0);drainEdges();finish("world_replaced_papyrus_reconcile");
        releaseSettings();
        lastToken_=token_;closedState_=-3;running_=false;resources_={};observed_={};
    }
    std::int32_t state(std::int32_t token)const noexcept {
        std::lock_guard lock(mutex_);
        if(!running_)return token==lastToken_ && token>0?closedState_:-1;
        if(token!=token_)return -1;
        const auto input=inputSnapshot();
        return active|(requested_?requestedExtended:0)|(transition_?pending:0)|(suspended_?suspended:0)|
            (input.down?rawPressed:0)|(ending_?ending:0)|(fault_?fault:0)|
            (observed_.equipped==Form::base?baseObserved:0)|(latch_?releaseRequired:0)|
            (observed_.equipped==Form::extended?extendedObserved:0);
    }
    // Tasklet-safe: owned memory only, same mutex -> inputMutex order as service.
    // Raw release invalidates work even when debounce avoids a physical swap.
    std::int32_t scanStamp(std::int32_t token,double now) {
        std::lock_guard lock(mutex_);
        const auto input=inputSnapshot();
        if(!running_ || token<=0 || token!=token_ || !desire(input) || !requested_ ||
           transition_ || !observed_.valid || !observed_.alive || observed_.menu ||
           !observed_.connected || observed_.equipped!=Form::extended ||
           !std::isfinite(now) || now<input.seen || now-input.seen>=.5)return 0;
        if(scanToken_!=token_ || scanEpoch_!=epoch_ || scanSerial_!=serial_ || scanReleases_!=input.releases) {
            if(scanCounter_==2147483647)return 0; // fail closed, never reuse an identity
            ++scanCounter_;scanToken_=token_;scanEpoch_=epoch_;scanSerial_=serial_;scanReleases_=input.releases;
        }
        return scanCounter_;
    }
    bool baseConfirmed(std::int32_t token)const noexcept {
        const auto bits=state(token);
        return bits==0 || (bits>0 && (bits&baseObserved)!=0 && (bits&(pending|requestedExtended))==0);
    }
    void dispatchFailure(Key task) noexcept {
        std::lock_guard lock(mutex_);
        if(running_ && task.token==token_ && task.epoch==epoch_)
            fail("game_thread_dispatch_timeout_papyrus_reconcile");
    }
    void service(Key task,double now,std::int64_t serviceQpc,std::uint32_t thread) noexcept {
        // Event delivery is outside the controller lock: synchronous SKSE event
        // subscribers may re-enter an API. A Papyrus recipient must also filter
        // the token and current requested state before applying queued effects.
        std::optional<TransitionLog> notice;
        typename Engine::Resources retained;
        try {
            std::unique_lock lock(mutex_);
            if(!running_ || task.token!=token_ || task.epoch!=epoch_)return;
            drainEdges();
            const auto previousDevice=observed_.device;
            observed_=engine_.observe(resources_,transition_.has_value());
            const auto input=inputSnapshot();
            if(input.releases>latchRelease_)latch_=false;
            if(previousDevice!=0xffffffff && observed_.device!=previousDevice){latch_=true;latchRelease_=input.releases;}
            publishedDevice_.store(observed_.connected?observed_.device:0xffffffff);
            if(!observed_.onMain){fail("wrong_thread_no_actor_writes");return;}
            if(!observed_.valid || observed_.equipped==Form::other){fail("invalid_or_other_form_papyrus_reconcile");return;}
            if(!observed_.alive && !ending_){ending_=true;bumpEpoch();}
            const auto sampleAge=now-(input.seen>0?input.seen:started_);
            if(observed_.menu || !observed_.connected || sampleAge>=.5){latch_=true;latchRelease_=input.releases;}
            if(now-started_>=330){ending_=true;}
            // A queued equip may not have read back yet. Safety cleanup must
            // restore settings immediately rather than wait for that readback.
            if((ending_ || suspended_ || latch_) && !releaseSettings()) {
                fail("planck_safety_restore_failed");return;
            }
            if(transition_) {
                auto& t=*transition_;
                if(observed_.node){t.node=observed_.node;t.nodeQpc=observed_.qpc;}
                if(observed_.body){t.body=observed_.body;t.bodyQpc=observed_.qpc;}
                if((observed_.equipped==Form::extended)==t.extend){t.readback=observed_.qpc;t.readbackForm=observed_.equippedId;finish("form_observed_collision_unknown");}
                else if(now-transitionAt_>=2){fail("readback_timeout_papyrus_reconcile");return;}
                else return; // Keep pending release; do not lose it or enqueue a no-op base request.
            }
            const bool target=desire(input);
            const bool actual=observed_.equipped==Form::extended;
            if(target==actual) {
                if constexpr(requires { engine_.maintainSettings(resources_,target); }) {
                    if(!engine_.maintainSettings(resources_,target)){fail("planck_reassert_failed");return;}
                }
            }
            if(target!=actual || (haveRequest_ && requested_!=target)) {
                const bool emergency=ending_ || suspended_ || latch_ || fault_;
                if(!emergency && now-lastRequest_<debounce_)return;
                TransitionLog t;t.token=token_;t.epoch=epoch_;t.serial=++serial_;t.extend=target;t.input=input;
                t.service=serviceQpc;t.serviceThread=thread;t.requestedForm=engine_.targetId(resources_,target);t.request=engine_.clock();
                transition_=t;transitionAt_=now;lastRequest_=now;requested_=target;haveRequest_=true;
                try{engine_.equip(resources_,target);}
                catch(...){fail("equip_exception_no_replay_papyrus_reconcile");return;}
                transition_->returned=engine_.clock();notice=*transition_;retained=resources_;eventOwed_=true;
                // No readiness predicate: this is a completed request, not a
                // claim that its queued equip or HIGGS physics has finished.
                observed_=engine_.observe(resources_,true);
                if(!observed_.onMain || !observed_.valid || observed_.equipped==Form::other){fail("post_request_reference_changed_papyrus_reconcile");return;}
                transition_->returnForm=observed_.equippedId;
                if(observed_.node){transition_->node=observed_.node;transition_->nodeQpc=observed_.qpc;}
                if(observed_.body){transition_->body=observed_.body;transition_->bodyQpc=observed_.qpc;}
            }
            if(ending_ && !transition_ && !requested_ && observed_.equipped==Form::base) {
                try{engine_.logStatus(token_,epoch_,"ended_base_observed");}catch(...){}
                releaseSettings();
                lastToken_=token_;closedState_=0;running_=false;publishedToken_.store(0);resources_={};
            }
            lock.unlock();
            if(notice){
                bool current=false;
                {std::lock_guard guard(mutex_);current=running_ && token_==notice->token && epoch_==notice->epoch && serial_==notice->serial;if(current && transition_)transition_->eventAttempted=true;}
                bool sent=false;
                if(current){try{engine_.event(retained,notice->extend,notice->token);sent=true;}catch(...){}}
                std::lock_guard guard(mutex_);
                if(transition_ && transition_->serial==notice->serial){transition_->eventSent=sent;eventOwed_=false;if(!sent)fail("event_failed_papyrus_reconcile");}
            }
        } catch(...) {
            try{std::lock_guard lock(mutex_);fail("service_exception_no_replay_papyrus_reconcile");}catch(...){}
        }
    }
};

// One queued or executing task. Never enqueue recursively from a service task;
// the independent bounded watchdog requests the next pass after it returns.
class Coalescer {
    std::atomic_bool pending_{false};
public:
    template<class Post,class Run> bool request(Key key,Post post,Run run) {
        bool expected=false;if(!key.token || !pending_.compare_exchange_strong(expected,true))return false;
        try{post([this,key,run]{try{run(key);}catch(...){}pending_.store(false);});}
        catch(...){pending_.store(false);throw;}
        return true;
    }
    bool queued()const noexcept{return pending_.load();}
};
} // namespace shinso::blade
