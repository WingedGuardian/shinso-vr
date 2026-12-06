// Additive v4.2 accounting only. All access is under the existing butoMutex.
// Contact removal and every existing world/cancel clear invalidate this state.
struct ButoCharge {
    RE::ActorHandle handle;
    std::int64_t lastChargedQPC=0;
};
std::vector<ButoCharge> butoCharges;
// Owned lethal damage outlives lane departure/cancel until the pending queue drains.
struct ButoLethalDamage {RE::ActorHandle handle;float damage=0;};
std::vector<ButoLethalDamage> butoLethalDamage;
std::vector<RE::ActorHandle> butoDeathAttempted;
std::int32_t butoTickNode=0;
std::uint64_t butoTickEpoch=0;
std::int64_t butoLastPulseQPC=0,butoPreviousPulseQPC=0;
bool butoHasLastPulse=false,butoHasPreviousPulse=false;
void butoResetCharges() noexcept {
    butoTickNode=0;++butoTickEpoch;butoDeathAttempted.clear();
    butoCharges.clear();butoLastPulseQPC=0;butoPreviousPulseQPC=0;
    butoHasLastPulse=false;butoHasPreviousPulse=false;
}
void butoForgetCharge(RE::ActorHandle handle) noexcept {
    std::erase_if(butoCharges,[&](const auto& c){return c.handle==handle;});
}
void butoBeginChargePulse(std::int64_t now,bool legacy) noexcept {
    butoPreviousPulseQPC=butoLastPulseQPC;butoHasPreviousPulse=butoHasLastPulse;
    butoLastPulseQPC=now;butoHasLastPulse=true;
    // A legacy damage pulse has paid its own interval. Never charge it again.
    if(legacy)butoCharges.clear();
}
double butoChargeSeconds(std::int64_t now,std::int64_t prior,bool hasPrior,
                        std::int64_t frequency,double maximum) noexcept {
    if(!hasPrior)return std::min(0.1,maximum);
    // A backwards diagnostic clock gets no credit. Subtract as double to avoid
    // signed overflow even for injected counter extremes.
    const double elapsed=std::max(0.0,(static_cast<double>(now)-static_cast<double>(prior))/static_cast<double>(frequency));
    return std::min(elapsed,maximum);
}
