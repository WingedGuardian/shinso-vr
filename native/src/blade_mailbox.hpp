#pragma once
#include "blade_controller.hpp"
#include <limits>

namespace shinso::blade {
enum class MailKind : std::uint32_t {probe=1,service=2};
enum class MailPhase {none,waitingPost,posted,executing};
enum class Proof {unbound,awaitingMain,posted,ready,failed};
enum class MailDecision {none,deferred,posted,postFailed,coalesced,notReady,inactive,stale,reentrant,identityRejected,probePassed,execute,timedOut};
struct Mail {
    MailKind kind=MailKind::probe;std::uint64_t ticket=0;Key key{};
    std::int64_t postedQpc=0;double postedSec=0;std::uint32_t posterThread=0;
};
struct MailResult {MailDecision decision=MailDecision::none;Mail mail{};std::uint32_t error=0;};
struct PostResult {bool accepted=false;std::uint32_t error=0;};
struct TimeoutResult {bool expired=false;Key key{};Mail mail{};};
// One owned window, one pending/executing request, scalar wire tickets only.
// Post() must have PostMessage semantics: enqueue or fail, never invoke inline.
class Mailbox {
    mutable std::mutex mutex_;
    Proof proof_=Proof::unbound;MailPhase phase_=MailPhase::none;
    std::uint32_t owner_=0,loadMain_=0;
    std::uint64_t nextTicket_=0;
    Mail pending_{};Key waitingKey_{};double waitingSince_=0;
    static bool same(Key a,Key b) noexcept{return a.token==b.token && a.epoch==b.epoch;}
    bool identity(std::uint32_t caller,std::uint32_t windowOwner,std::uint32_t loadMain,std::uint32_t engineMain)const noexcept {
        return owner_ && caller==owner_ && windowOwner==owner_ && loadMain_==owner_ && loadMain==owner_ && engineMain==owner_;
    }
    bool ticket()noexcept {
        if(nextTicket_==std::numeric_limits<std::uint64_t>::max()){proof_=Proof::failed;return false;}
        pending_.ticket=++nextTicket_;return true;
    }
public:
    bool bind(std::uint32_t creator,std::uint32_t owner,std::uint32_t loadMain)noexcept {
        std::lock_guard lock(mutex_);
        if(proof_!=Proof::unbound)return false;
        owner_=owner;loadMain_=loadMain;
        if(!owner || creator!=owner || loadMain!=owner){proof_=Proof::failed;return false;}
        proof_=Proof::awaitingMain;return true;
    }
    Proof proof()const noexcept {std::lock_guard lock(mutex_);return proof_;}
    bool ready()const noexcept{return proof()==Proof::ready;}
    bool needsWatchdog()const noexcept {const auto p=proof();return p==Proof::awaitingMain || p==Proof::posted;}
    bool executing()const noexcept {std::lock_guard lock(mutex_);return phase_==MailPhase::executing;}
    void fail()noexcept {
        std::lock_guard lock(mutex_);proof_=Proof::failed;
        if(phase_!=MailPhase::executing){phase_=MailPhase::none;pending_={};waitingKey_={};}
    }
    template<class Post> MailResult probe(std::uint32_t engineMain,double now,std::int64_t stamp,std::uint32_t poster,Post post) {
        std::lock_guard lock(mutex_);
        if(proof_!=Proof::awaitingMain)return {MailDecision::none};
        if(!engineMain)return {MailDecision::deferred}; // Main ctor has not published yet.
        if(engineMain!=owner_ || !std::isfinite(now) || stamp<=0){proof_=Proof::failed;return {MailDecision::identityRejected};}
        pending_={MailKind::probe,0,{},stamp,now,poster};
        if(!ticket())return {MailDecision::notReady};
        phase_=MailPhase::posted;proof_=Proof::posted;
        PostResult result;
        try{result=post(pending_);}catch(...){result.error=0xffffffff;}
        const auto sent=pending_;
        if(!result.accepted){proof_=Proof::failed;phase_=MailPhase::none;pending_={};return {MailDecision::postFailed,sent,result.error};}
        return {MailDecision::posted,sent};
    }
    template<class Post> MailResult request(Key key,double now,std::int64_t stamp,std::uint32_t poster,Post post) {
        std::lock_guard lock(mutex_);
        if(proof_!=Proof::ready)return {MailDecision::notReady};
        if(!key.token || !std::isfinite(now) || stamp<=0)return {MailDecision::inactive};
        // An executing actor call is not an undelivered message. Coalesced
        // requests during it must not start a delivery clock behind its back.
        if(phase_==MailPhase::executing)return {MailDecision::coalesced,pending_};
        if(!same(key,waitingKey_)){waitingKey_=key;waitingSince_=now;}
        if(phase_==MailPhase::posted)return {MailDecision::coalesced,pending_};
        pending_={MailKind::service,0,key,stamp,now,poster};
        if(!ticket())return {MailDecision::notReady};
        phase_=MailPhase::posted;
        PostResult result;
        try{result=post(pending_);}catch(...){result.error=0xffffffff;}
        if(!result.accepted){phase_=MailPhase::waitingPost;return {MailDecision::postFailed,pending_,result.error};}
        return {MailDecision::posted,pending_};
    }
    MailResult receive(MailKind kind,std::uint64_t wireTicket,std::uint64_t wireEpoch,Key current,
                       std::uint32_t caller,std::uint32_t windowOwner,std::uint32_t loadMain,std::uint32_t engineMain)noexcept {
        std::lock_guard lock(mutex_);
        if(phase_==MailPhase::executing)return {MailDecision::reentrant};
        if(phase_!=MailPhase::posted || pending_.ticket!=wireTicket || pending_.kind!=kind || pending_.key.epoch!=wireEpoch)return {MailDecision::stale};
        const auto mail=pending_;
        if(!identity(caller,windowOwner,loadMain,engineMain)) {
            proof_=Proof::failed;phase_=MailPhase::none;pending_={};return {MailDecision::identityRejected,mail};
        }
        if(kind==MailKind::probe) {
            if(proof_!=Proof::posted)return {MailDecision::notReady,mail};
            proof_=Proof::ready;phase_=MailPhase::none;pending_={};return {MailDecision::probePassed,mail};
        }
        if(proof_!=Proof::ready){phase_=MailPhase::none;pending_={};return {MailDecision::notReady,mail};}
        if(!current.token || !same(mail.key,current)){phase_=MailPhase::none;pending_={};return {MailDecision::stale,mail};}
        phase_=MailPhase::executing;
        if(same(waitingKey_,mail.key))waitingKey_={};
        return {MailDecision::execute,mail};
    }
    void complete(std::uint64_t ticketValue)noexcept {
        std::lock_guard lock(mutex_);
        if(phase_==MailPhase::executing && pending_.ticket==ticketValue){phase_=MailPhase::none;pending_={};}
    }
    TimeoutResult expire(Key current,double now)noexcept {
        std::lock_guard lock(mutex_);
        // Never abandon a service while its actor call is executing. This is
        // an undelivered-message deadline; equip readback has its own old bound.
        if(phase_==MailPhase::executing || !waitingKey_.token || !std::isfinite(now))return {};
        if(!same(waitingKey_,current)) {
            // An older watchdog snapshot must not clear a newer epoch's clock.
            return {};
        }
        if(now-waitingSince_<2)return {};
        TimeoutResult result{true,waitingKey_,pending_};
        waitingKey_={};phase_=MailPhase::none;pending_={};return result;
    }
};
inline const char* mailDecisionName(MailDecision d)noexcept {
    switch(d){case MailDecision::none:return "none";case MailDecision::deferred:return "awaiting_main_publication";
    case MailDecision::posted:return "posted";case MailDecision::postFailed:return "post_failed";
    case MailDecision::coalesced:return "coalesced";case MailDecision::notReady:return "unqualified";
    case MailDecision::inactive:return "inactive";case MailDecision::stale:return "stale";
    case MailDecision::reentrant:return "reentrant_rejected";case MailDecision::identityRejected:return "identity_rejected";
    case MailDecision::probePassed:return "probe_passed";case MailDecision::execute:return "game_thread";
    case MailDecision::timedOut:return "dispatch_timeout_no_actor_writes";}
    return "unknown";
}
} // namespace shinso::blade
