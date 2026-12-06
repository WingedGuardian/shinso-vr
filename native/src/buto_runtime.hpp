// Included in plugin.cpp's anonymous namespace, after unchanged v3.1 code.
#ifdef AddForm
#undef AddForm
#endif
namespace buto = shinso::buto;
#include "buto_engine.hpp"
std::mutex butoMutex;
std::vector<RE::ActorHandle> butoLethal;
struct ButoContact {
    RE::ActorHandle handle;
    buto::Contact state;
    bool seen=false;
};
std::vector<ButoContact> butoContacts;
#include "buto_charge.hpp"
struct ButoRow {
    RE::ActorHandle handle;
    RE::NiPointer<RE::Actor> actor;
    std::uint32_t form=0;
    float fwd=std::numeric_limits<float>::quiet_NaN(),perpSq=fwd;
    float maximumHealth=0,stamina=0,appliedDamage=0;
    buto::Reason reason=buto::Reason::pending;
    buto::Tier tier=buto::Tier::fodder;
    buto::Reaction reaction=buto::Reaction::none;
    bool blockingChecked=false,blocking=false,guardBreak=false,reactionIssued=false;
    bool cueSent=false,cueObserved=false,cueObservedBlocking=false,cueStop=false;
    double laneAge=0,standingAge=0;
    int posture=-1;
};
struct ButoLog {
    const char* operation;
    std::int64_t entry=qpc();
    DWORD thread=GetCurrentThreadId();
    bool queue=false;
    const char* status="ok";
    std::size_t marked=0,damaged=0,lethal=0,alarms=0,knocks=0,returned=0,pending=0;
    std::size_t staggers=0,recoils=0,cues=0,stops=0,unresolved=0,contacts=0,cleanupFaults=0;
    std::vector<ButoRow> rows;
    explicit ButoLog(const char* op) noexcept:operation(op) {
        try {queue=RE::TaskQueueInterface::ShouldUseTaskQueue();}
        catch(...){status="queue_probe_failed";}
    }
    void finish() noexcept {
        const auto exit=qpc();
        try {
            LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
            std::string detail;
            for(std::size_t i=0;i<rows.size();++i) {
                const auto& r=rows[i];
                const float perp=std::isfinite(r.perpSq)?std::sqrt(std::max(0.f,r.perpSq)):r.perpSq;
                detail+=fmt::format(" {}:{:08X}:fwd={}:perp={}:{}:tier={}:maxhp={}:damage={}:stamina={}:block_checked={}:blocking={}:guard_break={}:action={}:issued={}:cue_sent={}:cue_observed={}:cue_blocking={}:cue_stop={}:posture={}:lane_age={}:standing_age={}",
                    i,r.form,r.fwd,perp,buto::name(r.reason),static_cast<int>(r.tier),r.maximumHealth,r.appliedDamage,r.stamina,
                    r.blockingChecked,r.blocking,r.guardBreak,buto::reactionName(r.reaction),r.reactionIssued,r.cueSent,r.cueObserved,r.cueObservedBlocking,r.cueStop,r.posture,r.laneAge,r.standingAge);
            }
            spdlog::info("{} entry={} exit={} qpc_hz={} thread={} queue_entry={} scanned={} marked={} damaged={} lethal={} alarms={} knocks={} staggers={} recoils={} cues={} stops={} unresolved={} contacts={} cleanup_faults={} returned={} pending={} status={} targets=[{}]",
                operation,entry,exit,hz.QuadPart,thread,queue,rows.size(),marked,damaged,lethal,alarms,knocks,staggers,recoils,cues,stops,unresolved,contacts,cleanupFaults,returned,pending,status,detail);
        } catch(...) {}
    }
};
void butoStopContact(ButoContact& contact,ButoLog& log) {
    butoForgetCharge(contact.handle);
    if(!contact.state.blockStarted)return;
    ButoRow row;row.handle=contact.handle;row.actor=contact.handle.get();row.reason=buto::Reason::contactCleanup;
    if(!row.actor)++log.unresolved;
    else {row.form=row.actor->GetFormID();row.cueStop=butoAnimate(row.actor.get(),"blockStop");if(row.cueStop)++log.stops;}
    contact.state.blockStarted=false;log.rows.push_back(std::move(row));
}
void butoClearContacts(ButoLog& log) {
    butoResetCharges();
    try {log.rows.reserve(log.rows.size()+butoContacts.size());}catch(...){log.status="cleanup_log_allocation_failed";}
    for(auto& contact:butoContacts) {
        try {butoStopContact(contact,log);}
        catch(...) {contact.state.blockStarted=false;++log.cleanupFaults;log.status="cleanup_exception_no_replay";}
    }
    butoContacts.clear();
}
void butoDiscover(ButoLog& log,RE::Actor* caster,const buto::Lane& lane) {
    butoBeginChargePulse(log.entry, std::string_view(log.operation)=="ProcessButoPulse");
    auto* lists=RE::ProcessLists::GetSingleton();
    if(!lists){log.status="noProcessLists";return;}
    auto* player=RE::PlayerCharacter::GetSingleton();
    log.rows.reserve(lists->highActorHandles.size()+lists->middleHighActorHandles.size());
    auto append=[&](RE::ActorHandle handle) {
        ButoRow r;r.handle=handle;r.actor=handle.get();
        if(!r.actor)r.reason=buto::Reason::none;
        else {
            r.form=r.actor->GetFormID();
            if(r.actor.get()==caster)r.reason=buto::Reason::caster;
            else if(r.actor.get()==player)r.reason=buto::Reason::player;
            else if(std::any_of(log.rows.begin(),log.rows.end(),[&](const auto& old){return old.handle==handle;}))r.reason=buto::Reason::duplicate;
            else if(r.actor->IsDeleted())r.reason=buto::Reason::deleted;
            else if(r.actor->IsDead())r.reason=buto::Reason::dead;
            else if(!r.actor->Is3DLoaded())r.reason=buto::Reason::unloaded;
            else {
                const auto p=r.actor->GetPosition();
                if(!shinso::validOrigin(p.x,p.y,p.z))r.reason=buto::Reason::invalidPosition;
                else if(!lane.contains(p.x,p.y,p.z,r.fwd,r.perpSq))r.reason=buto::Reason::outside;
            }
        }
        log.rows.push_back(std::move(r));
    };
    for(const auto h:lists->highActorHandles)append(h);
    for(const auto h:lists->middleHighActorHandles)append(h);
    buto::order(log.rows);
}
std::vector<RE::Actor*> butoPulse(RE::StaticFunctionTag*,RE::Actor* caster,
    float ox,float oy,float oz,float dx,float dy,float dz,float range,float halfWidth,
    float damage,float knockForce,bool knock,RE::BGSListForm* marks,std::int32_t bloodCap) noexcept {
    ButoLog log("ProcessButoPulse");std::vector<RE::Actor*> result;
    try {
        const RE::NiPointer<RE::Actor> retained{caster};
        const buto::Lane lane{ox,oy,oz,dx,dy,dz,range,halfWidth};
        if(!lane.valid() || !std::isfinite(damage) || damage<0 || (knock && !shinso::validForce(knockForce)))log.status="invalidParameters";
        else {
            std::lock_guard lock(butoMutex);
            // A valid empty lane is the existing API's final pulse. It cleans
            // cues/state without requiring a live caster or touching the lethal queue.
            if(range==0) {butoClearContacts(log);log.status="empty_lane_cleanup";}
            else if(!caster || caster->IsDeleted() || caster->IsDead())log.status="invalidCaster";
            else {
                const auto origin=caster->GetPosition();
                if(!shinso::validOrigin(origin.x,origin.y,origin.z))log.status="invalidCasterOrigin";
                else {
                    LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
                    if(hz.QuadPart<=0)throw std::runtime_error("QPC frequency");
                    const double now=static_cast<double>(log.entry)/static_cast<double>(hz.QuadPart);
                    butoDiscover(log,caster,lane);
                    const auto cap=std::min(log.rows.size(),static_cast<std::size_t>(std::max(0,bloodCap)));
                    result.reserve(cap);butoLethal.reserve(butoLethal.size()+log.rows.size());
                    butoContacts.reserve(butoContacts.size()+log.rows.size());
                    for(auto& c:butoContacts)c.seen=false;
                    using Damage=void(*)(void*,std::uint32_t,RE::Actor*,const RE::BSFixedString*,float);
                    const REL::Relocation<Damage> damageAV{REL::Offset(0x9848B0)};
                    const RE::BSFixedString health{"Health"},stamina{"Stamina"};
                    using Alarm=void(*)(void*,std::uint32_t,RE::Actor*);
                    const REL::Relocation<Alarm> alarm{REL::Offset(0x986530)};
                    for(auto& r:log.rows) {
                        if(r.reason!=buto::Reason::pending)continue;
                        auto* actor=r.actor.get();
                        if(actor->IsDeleted()){r.reason=buto::Reason::deleted;continue;}
                        if(actor->IsDead()){r.reason=buto::Reason::dead;continue;}
                        if(!actor->Is3DLoaded()){r.reason=buto::Reason::unloaded;continue;}
                        if(marks && !marks->HasForm(actor)){marks->AddForm(actor);++log.marked;}
                        const float hp=actor->GetActorValue(RE::ActorValue::kHealth);
                        r.maximumHealth=actor->GetActorValueMax(RE::ActorValue::kHealth);
                        r.stamina=actor->GetActorValue(RE::ActorValue::kStamina);
                        if(!std::isfinite(hp) || !std::isfinite(r.maximumHealth) || r.maximumHealth<0 || !std::isfinite(r.stamina)) {
                            r.reason=buto::Reason::invalidHealth;continue;
                        }
                        r.tier=butoTier(actor,r.maximumHealth);
                        const bool rawBlocking=butoBlocking(actor,r.blockingChecked);
                        const auto posture=butoPosture(actor);
                        auto it=std::find_if(butoContacts.begin(),butoContacts.end(),[&](const auto& c){return c.handle==r.handle;});
                        buto::Contact next;
                        if(it!=butoContacts.end())next=it->state;
                        else next.firstInLane=now;
                        r.cueObserved=next.cuePending;r.cueObservedBlocking=rawBlocking;next.cuePending=false;
                        auto decision=buto::decide(next,r.tier,posture,now,rawBlocking,r.stamina,damage,knock);
                        r.blocking=decision.blocking;r.guardBreak=decision.guardBreak;r.posture=static_cast<int>(posture);
                        r.laneAge=now-next.firstInLane;r.standingAge=next.hasStandingSince?now-next.standingSince:0;
                        if(hp<=decision.damage) {
                            if(std::find(butoLethal.begin(),butoLethal.end(),r.handle)==butoLethal.end())butoLethal.push_back(r.handle);
                            r.reason=buto::Reason::lethalDeferred;++log.lethal;continue;
                        }
                        if(it==butoContacts.end()) {butoContacts.push_back({r.handle,next,true});it=std::prev(butoContacts.end());}
                        else {it->state=next;it->seen=true;}
                        auto& state=it->state;
                        if(!state.cueAttempted) {
                            state.cueAttempted=true;
                            const auto p=actor->GetPosition();
                            if(r.tier!=buto::Tier::fodder && !rawBlocking && r.stamina>0 && posture!=buto::Posture::down &&
                                buto::facesCaster(p.x,p.y,actor->GetAngleZ(),origin.x,origin.y)) {
                                state.blockStarted=butoAnimate(actor,"blockStart");state.cuePending=true;
                                r.cueSent=state.blockStarted;if(r.cueSent)++log.cues;
                            }
                        }
                        damageAV(nullptr,0,actor,&health,decision.damage);
                        r.appliedDamage=decision.damage;r.reason=buto::Reason::hit;++log.damaged;
                        if(decision.staminaDrain>0)damageAV(nullptr,0,actor,&stamina,decision.staminaDrain);
                        if(!actor->IsInCombat()) {
                            alarm(nullptr,0,actor);++log.alarms;
                            if(!actor->IsDead() && !caster->IsDead())actor->StartCombat(caster);
                        }
                        r.reaction=decision.reaction;
                        if(butoReact(actor,origin,knockForce,decision.reaction)) {
                            r.reactionIssued=true;buto::dispatched(state,decision.reaction,now);
                            if(decision.reaction==buto::Reaction::knock){r.reason=buto::Reason::hitKnock;++log.knocks;}
                            else if(decision.reaction==buto::Reaction::shieldRecoil)++log.recoils;
                            else ++log.staggers;
                        }
                        if(result.size()<cap && !actor->IsDead() && actor->Is3DLoaded())result.push_back(actor);
                    }
                    log.rows.reserve(log.rows.size()+butoContacts.size());
                    for(auto it=butoContacts.begin();it!=butoContacts.end();) {
                        if(!it->seen){butoStopContact(*it,log);it=butoContacts.erase(it);}else ++it;
                    }
                }
            }
            log.pending=butoLethal.size();log.contacts=butoContacts.size();
        }
    } catch(...) {log.status="exception_no_replay";}
    log.returned=result.size();log.finish();return result;
}
std::vector<RE::Actor*> butoTakeLethal(RE::StaticFunctionTag*) noexcept {
    ButoLog log("ProcessButoTakeLethal");std::vector<RE::Actor*> result;
    try {
        std::lock_guard lock(butoMutex);
        log.rows.reserve(butoLethal.size());result.reserve(butoLethal.size());
        for(const auto h:butoLethal) {
            ButoRow r;r.handle=h;r.actor=h.get();
            if(!r.actor)r.reason=buto::Reason::none;
            else {
                r.form=r.actor->GetFormID();
                if(r.actor->IsDeleted())r.reason=buto::Reason::deleted;
                else if(r.actor->IsDead())r.reason=buto::Reason::dead;
                else if(!r.actor->Is3DLoaded())r.reason=buto::Reason::unloaded;
                else {result.push_back(r.actor.get());r.reason=buto::Reason::taken;}
            }
            log.rows.push_back(std::move(r));
        }
        butoLethal.clear();
    } catch(...) {log.status="exception_before_take";result.clear();}
    log.returned=result.size();log.finish();return result;
}
void clearButo(const char* reason) noexcept {
    ButoLog log(reason);
    try {std::lock_guard lock(butoMutex);log.lethal=butoLethal.size();butoLethal.clear();butoLethalDamage.clear();butoClearContacts(log);}
    catch(...){log.status="exception";}
    log.finish();
}
