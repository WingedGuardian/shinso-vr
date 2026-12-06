// v4.4 private cosmetic scan. No contact/charge/combat-state writes.
// Snapshot references under the SDK's cell-list lock; dispatch FX after it exits.
struct LaneBloodTarget {
    RE::NiPointer<RE::Actor> actor;
    double distanceSquared=0;
};
std::vector<LaneBloodTarget> butoBloodTargets(RE::Actor* caster,const buto::Lane& lane,std::int32_t cap) {
    std::vector<LaneBloodTarget> targets;
    if(cap<=0 || lane.range==0)return targets;
    auto* player=RE::PlayerCharacter::GetSingleton();
    auto append=[&](RE::Actor* actor) {
        if(!actor || actor==caster || actor==player || actor->IsDeleted() || !actor->Is3DLoaded())return;
        if(std::any_of(targets.begin(),targets.end(),[&](const auto& t){return t.actor.get()==actor;}))return;
        const auto p=actor->GetPosition();float fwd=0,perp=0;
        if(!shinso::validOrigin(p.x,p.y,p.z) || !lane.contains(p.x,p.y,p.z,fwd,perp))return;
        const double x=static_cast<double>(p.x)-lane.ox,y=static_cast<double>(p.y)-lane.oy,z=static_cast<double>(p.z)-lane.oz;
        targets.push_back({RE::NiPointer<RE::Actor>{actor},x*x+y*y+z*z});
    };
    if(auto* world=RE::TES::GetSingleton()) {
        world->ForEachReference([&](RE::TESObjectREFR* reference) {
            if(reference)append(reference->As<RE::Actor>());
            return RE::BSContainer::ForEachResult::kContinue;
        });
    }
    // Include active actor handles as well; de-duplicate against loaded cells.
    if(auto* lists=RE::ProcessLists::GetSingleton()) {
        for(const auto h:lists->highActorHandles){const auto a=h.get();append(a.get());}
        for(const auto h:lists->middleHighActorHandles){const auto a=h.get();append(a.get());}
    }
    std::sort(targets.begin(),targets.end(),[](const auto& a,const auto& b) {
        return a.distanceSquared!=b.distanceSquared ? a.distanceSquared<b.distanceSquared :
            a.actor->GetFormID()<b.actor->GetFormID();
    });
    if(targets.size()>static_cast<std::size_t>(cap))targets.resize(static_cast<std::size_t>(cap));
    return targets;
}
inline bool laneBloodLoaded(RE::Actor* actor) {
    return actor && !actor->IsDeleted() && actor->Is3DLoaded();
}
std::int32_t butoLaneBlood(RE::BSScript::IVirtualMachine* vm,RE::VMStackID stack,RE::StaticFunctionTag*,
    std::vector<RE::Actor*> targets,RE::BGSImpactDataSet* impact,RE::TESSound* slash,
    RE::BGSReferenceEffect* spray,float duration,std::int32_t initialNode) noexcept {
    const auto entry=qpc();const auto thread=GetCurrentThreadId();
    std::int32_t next=bloodNodeIndex(initialNode);
    bool queue=false;const char* status="ok";
    std::size_t eligible=0,impacts=0,sounds=0,sprays=0;
    std::vector<BloodRecord> records;
    try {
        queue=RE::TaskQueueInterface::ShouldUseTaskQueue();
        if(!vm)status="missing_vm";
        else {
            records.reserve(targets.size());
            const RE::BSFixedString nodes[]{"NPC Spine2 [Spn2]","NPC L Clavicle [LClv]",
                "NPC R Clavicle [RClv]","NPC Head [Head]","NPC Pelvis [Pelv]"};
            // Actual vanilla Papyrus wrappers. Their VM/stack arguments are
            // forwarded from the SDK long-signature callback, including errors.
            using Random=float(*)(RE::BSScript::IVirtualMachine*,RE::VMStackID,RE::StaticFunctionTag*,float,float);
            using Impact=bool(*)(RE::BSScript::IVirtualMachine*,RE::VMStackID,RE::TESObjectREFR*,
                RE::BGSImpactDataSet*,const RE::BSFixedString*,float,float,float,float,bool,bool);
            using Sound=std::int32_t(*)(RE::BSScript::IVirtualMachine*,RE::VMStackID,RE::TESSound*,RE::TESObjectREFR*);
            using Spray=void(*)(RE::BSScript::IVirtualMachine*,RE::VMStackID,RE::BGSReferenceEffect*,RE::TESObjectREFR*,float,RE::TESObjectREFR*);
            const REL::Relocation<Random> random{REL::Offset(0x9F32C0)};
            const REL::Relocation<Impact> playImpact{REL::Offset(0x9D06C0)};
            const REL::Relocation<Sound> playSound{REL::Offset(0x9EF150)};
            const REL::Relocation<Spray> playSpray{REL::Offset(0x9A4E00)};
            const bool validDuration=std::isfinite(duration);
            if(spray && !validDuration)status="invalid_spray_duration_skipped";
            for(auto* target:targets) {
                BloodRecord row;
                if(!target)row.reason="none";
                else {
                    const RE::NiPointer<RE::Actor> retained{target};
                    row.form=target->GetFormID();
                    if(target->IsDeleted())row.reason="deleted";
                    else if(!target->Is3DLoaded())row.reason="unloaded";
                    else {
                        row.node=next;next=(next+1)%5;++eligible;
                        records.push_back(row);auto& record=records.back();
                        record.reason="processed";
                        if(impact) {
                            const float x=random(vm,stack,nullptr,-1.f,1.f);
                            const float y=random(vm,stack,nullptr,-1.f,1.f);
                            record.impactAttempt=true;++impacts;
                            record.impactResult=playImpact(vm,stack,target,impact,&nodes[record.node],x,y,-.3f,96.f,false,false);
                        }
                        if(!laneBloodLoaded(target)){record.reason="state_changed";continue;}
                        if(slash) {
                            record.soundAttempt=true;++sounds;
                            record.soundID=playSound(vm,stack,slash,target);
                        }
                        if(!laneBloodLoaded(target)){record.reason="state_changed";continue;}
                        if(spray && validDuration) {
                            playSpray(vm,stack,spray,target,duration,nullptr);
                            record.sprayIssued=true;++sprays;
                        }
                        continue;
                    }
                }
                records.push_back(row);
            }
        }
    } catch(...) {
        status="exception_no_replay";
        if(!records.empty())records.back().reason="exception_no_replay";
    }
    const auto exit=qpc();
    try {
        LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
        std::string detail;
        for(std::size_t i=0;i<records.size();++i) {
            const auto& r=records[i];
            detail+=fmt::format(" {}:{:08X}:{}:node={}:impact_attempt={}:impact_result={}:sound_attempt={}:sound_id={}:spray_issued={}",
                i,r.form,r.reason,r.node,r.impactAttempt,r.impactResult,r.soundAttempt,r.soundID,r.sprayIssued);
        }
        spdlog::info("ButoLaneBlood entry={} exit={} qpc_hz={} thread={} queue_entry={} stack={} input={} eligible={} impacts={} sounds={} sprays={} initial_node={} next_node={} status={} targets=[{}]",
            entry,exit,hz.QuadPart,thread,queue,stack,targets.size(),eligible,impacts,sounds,sprays,initialNode,next,status,detail);
    } catch(...) {}
    return next;
}
