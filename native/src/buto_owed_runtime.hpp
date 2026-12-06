// v4.2 additive entry point; old native callback bodies are unchanged.
struct ButoAccounting {double chargeSec=0;float damage=0;bool evaluated=false,essential=false,healthReadback=false;float healthBefore=0,healthAfter=0;};
struct ButoOwedLog;
void butoFinalizeLethalDamage(const ButoOwedLog&) noexcept;
struct ButoOwedLog:ButoLog {
    std::vector<ButoAccounting> accounting;
    using ButoLog::ButoLog;
    void finish() noexcept {
        butoFinalizeLethalDamage(*this);
        const auto exit=qpc();
        try {
            LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
            std::string detail;
            for(std::size_t i=0;i<rows.size();++i) {
                const auto& r=rows[i];
                const auto a=i<accounting.size()?accounting[i]:ButoAccounting{};
                const float perp=std::isfinite(r.perpSq)?std::sqrt(std::max(0.f,r.perpSq)):r.perpSq;
                detail+=fmt::format(" {}:{:08X}:fwd={}:perp={}:{}:tier={}:maxhp={}:damage={}:applied_damage={}:charge_sec={}:charged={}:stamina={}:block_checked={}:blocking={}:guard_break={}:action={}:issued={}:cue_sent={}:cue_observed={}:cue_blocking={}:cue_stop={}:posture={}:lane_age={}:standing_age={}:essential={}:health_before={}:health_readback={}:health_after={}",
                    i,r.form,r.fwd,perp,buto::name(r.reason),static_cast<int>(r.tier),r.maximumHealth,a.damage,r.appliedDamage,a.chargeSec,a.evaluated,r.stamina,
                    r.blockingChecked,r.blocking,r.guardBreak,buto::reactionName(r.reaction),r.reactionIssued,r.cueSent,r.cueObserved,r.cueObservedBlocking,r.cueStop,r.posture,r.laneAge,r.standingAge,a.essential,a.healthBefore,a.healthReadback,a.healthAfter);
            }
            spdlog::info("{} entry={} exit={} qpc_hz={} thread={} queue_entry={} scanned={} marked={} damaged={} lethal={} alarms={} knocks={} staggers={} recoils={} cues={} stops={} unresolved={} contacts={} cleanup_faults={} returned={} pending={} status={} targets=[{}]",
                operation,entry,exit,hz.QuadPart,thread,queue,rows.size(),marked,damaged,lethal,alarms,knocks,staggers,recoils,cues,stops,unresolved,contacts,cleanupFaults,returned,pending,status,detail);
        } catch(...) {}
    }
};
void butoFinalizeLethalDamage(const ButoOwedLog& log) noexcept {
    try {
        std::lock_guard lock(butoMutex);
        std::erase_if(butoLethalDamage,[](const auto& c){return std::find(butoLethal.begin(),butoLethal.end(),c.handle)==butoLethal.end();});
        for(std::size_t i=0;i<log.rows.size() && i<log.accounting.size();++i) {
            const auto& row=log.rows[i];const auto& account=log.accounting[i];
            if(row.reason!=buto::Reason::lethalDeferred || !account.evaluated ||
               std::find(butoLethal.begin(),butoLethal.end(),row.handle)==butoLethal.end())continue;
            auto it=std::find_if(butoLethalDamage.begin(),butoLethalDamage.end(),[&](const auto& c){return c.handle==row.handle;});
            if(it==butoLethalDamage.end())butoLethalDamage.push_back({row.handle,account.damage});
            else it->damage=account.damage;
        }
    } catch(...) {} // Missing metadata is handled explicitly by the new death path.
}
std::vector<RE::Actor*> butoPulseOwed(RE::StaticFunctionTag*,RE::Actor* caster,
    float ox,float oy,float oz,float dx,float dy,float dz,float range,float halfWidth,
    float dps,float maxChargeSec,float knockForce,bool knock,RE::BGSListForm* marks,std::int32_t bloodCap) noexcept {
    ButoOwedLog log("ProcessButoPulseOwed");std::vector<RE::Actor*> result;
    try {
        const RE::NiPointer<RE::Actor> retained{caster};
        const buto::Lane lane{ox,oy,oz,dx,dy,dz,range,halfWidth};
        if(!lane.valid() || !std::isfinite(dps) || dps<0 || !std::isfinite(maxChargeSec) || maxChargeSec<0 ||
            static_cast<double>(dps)*maxChargeSec>std::numeric_limits<float>::max() || (knock && !shinso::validForce(knockForce)))log.status="invalidParameters";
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
                    log.accounting.resize(log.rows.size());
                    butoCharges.reserve(butoCharges.size()+log.rows.size());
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
                        auto chargeIt=std::find_if(butoCharges.begin(),butoCharges.end(),[&](const auto& c){return c.handle==r.handle;});
                        const bool continued=it!=butoContacts.end() && chargeIt!=butoCharges.end();
                        const auto prior=continued?chargeIt->lastChargedQPC:butoPreviousPulseQPC;
                        const double charge=butoChargeSeconds(log.entry,prior,continued || butoHasPreviousPulse,hz.QuadPart,maxChargeSec);
                        const float damage=static_cast<float>(static_cast<double>(dps)*charge);
                        auto& account=log.accounting[static_cast<std::size_t>(&r-log.rows.data())];
                        account.chargeSec=charge;account.evaluated=true;account.essential=actor->IsEssential();account.healthBefore=hp;
                        r.cueObserved=next.cuePending;r.cueObservedBlocking=rawBlocking;next.cuePending=false;
                        auto decision=buto::decide(next,r.tier,posture,now,rawBlocking,r.stamina,damage,knock);
                        r.blocking=decision.blocking;r.guardBreak=decision.guardBreak;r.posture=static_cast<int>(posture);
                        r.laneAge=now-next.firstInLane;r.standingAge=next.hasStandingSince?now-next.standingSince:0;
                        account.damage=decision.damage;
                        // Commit credit before any gameplay call. An exception must never replay
                        // an interval whose engine dispatch may already have begun.
                        if(chargeIt==butoCharges.end())butoCharges.push_back({r.handle,log.entry});
                        else chargeIt->lastChargedQPC=log.entry;
                        if(it==butoContacts.end()) {butoContacts.push_back({r.handle,next,true});it=std::prev(butoContacts.end());}
                        else {it->state=next;it->seen=true;}
                        // Essential status can come from a quest alias, independently of base flags.
                        // Kill() cannot deliver their owed damage; let normal Health damage
                        // enter the engine-owned bleedout path without corpse handoff.
                        if(hp<=decision.damage && !account.essential) {
                            if(std::find(butoLethal.begin(),butoLethal.end(),r.handle)==butoLethal.end())butoLethal.push_back(r.handle);
                            r.reason=buto::Reason::lethalDeferred;++log.lethal;continue;
                        }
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
                        account.healthAfter=actor->GetActorValue(RE::ActorValue::kHealth);account.healthReadback=true;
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
