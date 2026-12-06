// Included inside plugin.cpp's anonymous namespace. No scheduling or hooks.
inline bool butoHasProcess(RE::Actor* actor) noexcept {
    return actor && !actor->IsDeleted() && !actor->IsDead() && actor->Is3DLoaded() &&
        actor->GetActorRuntimeData().currentProcess;
}
inline bool butoBlocking(RE::Actor* actor,bool& checked) {
    checked=butoHasProcess(actor);
    return checked && actor->IsBlocking();
}
inline buto::Posture butoPosture(RE::Actor* actor) noexcept {
    switch(actor->GetKnockState()) {
    case RE::KNOCK_STATE_ENUM::kNormal:return buto::Posture::standing;
    case RE::KNOCK_STATE_ENUM::kGetUp:return buto::Posture::gettingUp;
    default:return buto::Posture::down; // queued/lead-in/out/unknown are not standing
    }
}
inline buto::Tier butoTier(RE::Actor* actor,float maximumHealth) {
    auto* race=actor->GetRace();
    const auto raceID=race?race->GetFormID():0;
    auto* dragonKeyword=RE::TESForm::LookupByID<RE::BGSKeyword>(0x35D59);
    const bool dragon=race && dragonKeyword && race->HasKeyword(dragonKeyword);
    return buto::classify(maximumHealth,actor->GetLevel(),
        raceID==0x131F9 || raceID==0xCAE13,raceID==0x131F1,dragon);
}
inline bool butoAnimate(RE::Actor* actor,const char* event) {
    return butoHasProcess(actor) && actor->NotifyAnimationGraph(RE::BSFixedString{event});
}
inline bool butoReact(RE::Actor* actor,const RE::NiPoint3& origin,float force,buto::Reaction reaction) {
    if(!butoHasProcess(actor))return false;
    if(reaction==buto::Reaction::knock) {
        if(actor->GetProcessLevel()!=RE::PROCESS_TYPE::kHigh)return false;
        auto* process=actor->GetActorRuntimeData().currentProcess;
        if(!process)return false;
        process->KnockExplosion(actor,origin,force);
        return true; // issued request, not proof of physics completion
    }
    if(reaction==buto::Reaction::shieldRecoil)return butoAnimate(actor,"blockHitStart");
    if(reaction!=buto::Reaction::heavyStagger && reaction!=buto::Reaction::regularStagger)return false;
    const auto p=actor->GetPosition();
    const float yaw=actor->GetAngleZ();
    if(!std::isfinite(yaw))return false;
    constexpr float tau=6.2831853071795864769f;
    float direction=std::fmod(std::atan2(origin.x-p.x,origin.y-p.y)-yaw,tau);
    if(direction<0)direction+=tau;
    const float magnitude=reaction==buto::Reaction::heavyStagger?1.f:.5f;
    if(!actor->SetGraphVariableFloat(RE::BSFixedString{"staggerMagnitude"},magnitude))return false;
    if(!actor->SetGraphVariableFloat(RE::BSFixedString{"staggerDirection"},direction/tau))return false;
    return butoAnimate(actor,"staggerStart");
}
