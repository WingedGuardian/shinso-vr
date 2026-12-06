// Ordinary v4.3 native. No latent wrapper or native corpse impulse.
struct ButoDeathRecord {
    std::uint32_t form=0;
    const char* status="pending";
    float charged=0,health=0,damage=0;
    bool owned=false,startAttempt=false,startDone=false,damageAttempt=false,damageDone=false;
    bool animationAttempt=false,animationDone=false,endAttempt=false,endDone=false;
    bool cleanup=false,dead=false,returned=false;
};
inline bool butoDeathReference(RE::Actor* actor) {
    return actor && !actor->IsDeleted() && actor->Is3DLoaded();
}
void butoFinishDeath(RE::BSScript::IVirtualMachine* vm,RE::VMStackID stack,
                     RE::Actor* actor,ButoDeathRecord& row) noexcept {
    using Deferred=void(*)(RE::BSScript::IVirtualMachine*,RE::VMStackID,RE::Actor*);
    using Damage=void(*)(void*,std::uint32_t,RE::Actor*,const RE::BSFixedString*,float);
    using Animation=void(*)(RE::BSScript::IVirtualMachine*,RE::VMStackID,RE::StaticFunctionTag*,RE::TESObjectREFR*,const RE::BSFixedString*);
    const REL::Relocation<Deferred> start{REL::Offset(0x988110)},end{REL::Offset(0x988120)};
    const REL::Relocation<Damage> damage{REL::Offset(0x9848B0)};
    const REL::Relocation<Animation> animate{REL::Offset(0x9A7F40)};
    const RE::BSFixedString health{"Health"},event{"RagdollInstant"};
    try {
        row.startAttempt=true;start(vm,stack,actor);row.startDone=true;
        if(!butoDeathReference(actor))throw std::runtime_error("death reference changed");
        row.health=actor->GetActorValue(RE::ActorValue::kHealth);
        if(!std::isfinite(row.health) || !std::isfinite(row.charged) || row.charged<0)
            throw std::runtime_error("invalid death health/charge");
        row.damage=std::max(row.charged,row.health);
        row.damageAttempt=true;damage(vm,stack,actor,&health,row.damage);row.damageDone=true;
        if(!butoDeathReference(actor))throw std::runtime_error("death reference changed");
        row.animationAttempt=true;animate(vm,stack,nullptr,actor,&event);row.animationDone=true;
        if(actor->IsDeleted())throw std::runtime_error("deleted death reference");
        row.endAttempt=true;end(vm,stack,actor);row.endDone=true;
        row.dead=actor->IsDead();
        if(!row.dead)row.status="death_not_confirmed";
        else if(!butoDeathReference(actor))row.status="completed_not_loaded";
        else {row.status="completed";row.returned=true;}
    } catch(...) {
        row.status="exception_no_replay";
        // At most one end attempt, including an uncertain/throwing start.
        // A retained, unloaded actor still needs its deferred-death flag released.
        if(row.startAttempt && !row.endAttempt) {
            row.cleanup=true;
            try {
                if(!actor->IsDeleted()) {row.endAttempt=true;end(vm,stack,actor);row.endDone=true;}
            } catch(...) {row.status="end_cleanup_failed_no_replay";}
        }
        row.returned=false;
    }
}
std::vector<RE::Actor*> butoTick(RE::BSScript::IVirtualMachine* vm,RE::VMStackID stack,RE::StaticFunctionTag*,
    RE::Actor* caster,float ox,float oy,float oz,float dx,float dy,float dz,float range,float halfWidth,
    float dps,float maxChargeSec,float knockForce,bool knock,RE::BGSListForm* marks,std::int32_t bloodCap,
    RE::BGSImpactDataSet* impact,RE::TESSound* slash,RE::BGSReferenceEffect* spray,float sprayDuration,
    bool detect,bool nativeDeath) noexcept {
    const auto entry=qpc();const auto thread=GetCurrentThreadId();
    const char* status="ok";bool queue=false,detectAttempt=false,detectDone=false;
    std::size_t survivorCount=0,drainedCount=0,completed=0;
    std::int32_t beforeNode=0,afterNode=0;
    ButoTickCapture capture;std::vector<ButoDeathRecord> records;
    std::vector<RE::Actor*> result;
    try {
        std::unique_lock serial(butoTickMutex,std::try_to_lock);
        queue=RE::TaskQueueInterface::ShouldUseTaskQueue();
        const RE::NiPointer<RE::Actor> retained{caster};
        const buto::Lane lane{ox,oy,oz,dx,dy,dz,range,halfWidth};
        if(!serial.owns_lock())status="tick_busy_no_replay";
        else if(!vm)status="missing_vm";
        else if(!lane.valid() || !std::isfinite(dps) || dps<0 || !std::isfinite(maxChargeSec) || maxChargeSec<0 ||
                static_cast<double>(dps)*maxChargeSec>std::numeric_limits<float>::max() || (knock && !shinso::validForce(knockForce)))status="invalidParameters";
        else if(range!=0 && (!caster || caster->IsDeleted() || caster->IsDead() ||
                !shinso::validOrigin(caster->GetPosition().x,caster->GetPosition().y,caster->GetPosition().z)))status="invalidCaster";
        else {
            ButoTickCaptureScope scope(capture);
            // Reserve metadata before any combat; bookkeeping never depends on a formatted log.
            {
                std::lock_guard lock(butoMutex);
                const auto* lists=RE::ProcessLists::GetSingleton();
                const auto count=lists?lists->highActorHandles.size()+lists->middleHighActorHandles.size():0;
                butoLethalDamage.reserve(butoLethalDamage.size()+count);
            }
            if(detect && caster && !caster->IsDeleted() && !caster->IsDead()) {
                using Detect=void(*)(RE::BSScript::IVirtualMachine*,RE::VMStackID,RE::TESObjectREFR*,RE::Actor*,std::int32_t);
                const REL::Relocation<Detect> detection{REL::Offset(0x9CE210)};
                detectAttempt=true;detection(vm,stack,caster,caster,100);detectDone=true;
            }
            auto survivors=butoPulseOwed(nullptr,caster,ox,oy,oz,dx,dy,dz,range,halfWidth,dps,maxChargeSec,knockForce,knock,marks,bloodCap);
            survivorCount=survivors.size();
            if(bloodCap>0) {
                std::uint64_t epoch=0;
                {std::lock_guard lock(butoMutex);beforeNode=butoTickNode;epoch=butoTickEpoch;}
                const auto bloodTargets=butoBloodTargets(caster,lane,bloodCap);
                std::vector<RE::Actor*> bloodActors;bloodActors.reserve(bloodTargets.size());
                for(const auto& target:bloodTargets)bloodActors.push_back(target.actor.get());
                const auto next=butoLaneBlood(vm,stack,nullptr,std::move(bloodActors),impact,slash,spray,sprayDuration,beforeNode);
                {std::lock_guard lock(butoMutex);if(epoch==butoTickEpoch)butoTickNode=next;afterNode=butoTickNode;}
            } else {std::lock_guard lock(butoMutex);beforeNode=afterNode=butoTickNode;}
            auto drained=butoTakeLethal(nullptr);drainedCount=drained.size();
            result.reserve(drained.size());records.resize(drained.size());
            for(std::size_t i=0;i<drained.size();++i) {
                auto& row=records[i];
                const RE::NiPointer<RE::Actor> actor{drained[i]};
                if(!actor){row.status="none";continue;}
                row.form=actor->GetFormID();
                if(actor->IsDeleted()){row.status="deleted";continue;}
                if(actor->IsDead()){row.status="already_dead";continue;}
                if(!actor->Is3DLoaded()){row.status="unloaded";continue;}
                if(!nativeDeath){row.status="papyrus_sequence";row.returned=true;result.push_back(actor.get());continue;}
                const auto handle=actor->GetHandle();
                {
                    std::lock_guard lock(butoMutex);
                    const auto charge=std::find_if(butoLethalDamage.begin(),butoLethalDamage.end(),[&](const auto& c){return c.handle==handle;});
                    if(charge==butoLethalDamage.end()){row.status="missing_owned_charge";continue;}
                    row.owned=true;row.charged=charge->damage;
                    if(std::find(butoDeathAttempted.begin(),butoDeathAttempted.end(),handle)!=butoDeathAttempted.end()) {
                        row.status="replay_suppressed";continue;
                    }
                    butoDeathAttempted.push_back(handle); // Claim before the first possibly partial engine call.
                }
                butoFinishDeath(vm,stack,actor.get(),row);
                if(row.returned){result.push_back(actor.get());++completed;}
            }
            {
                std::lock_guard lock(butoMutex);
                std::erase_if(butoLethalDamage,[](const auto& c){return std::find(butoLethal.begin(),butoLethal.end(),c.handle)==butoLethal.end();});
            }
        }
    } catch(...) {status="exception_no_replay";}
    const auto exit=qpc();
    try {
        LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);std::string detail;
        for(std::size_t i=0;i<records.size();++i) {
            const auto& r=records[i];
            detail+=fmt::format(" {}:{:08X}:{}:owned={}:charged_damage={}:health={}:damage={}:start_attempt={}:start_done={}:damage_attempt={}:damage_done={}:animation_attempt={}:animation_done={}:end_attempt={}:end_done={}:cleanup={}:dead={}:returned={}",
                i,r.form,r.status,r.owned,r.charged,r.health,r.damage,r.startAttempt,r.startDone,r.damageAttempt,r.damageDone,r.animationAttempt,r.animationDone,r.endAttempt,r.endDone,r.cleanup,r.dead,r.returned);
        }
        spdlog::info("ProcessButoTick entry={} exit={} qpc_hz={} thread={} queue_entry={} stack={} native_death={} detect_attempt={} detect_done={} survivors={} blood_cap={} node_before={} node_after={} drained={} completed={} returned={} phase_records={} phase_log_failed={} status={} phases=[{}] deaths=[{}]",
            entry,exit,hz.QuadPart,thread,queue,stack,nativeDeath,detectAttempt,detectDone,survivorCount,bloodCap,beforeNode,afterNode,drainedCount,completed,result.size(),capture.records,capture.failed,status,capture.phases,detail);
    } catch(...) {}
    return result;
}
