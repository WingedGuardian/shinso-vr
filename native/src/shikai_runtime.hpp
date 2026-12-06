// Additive adapter; included after the unchanged blade runtime.
#include <deque>

namespace shikai=::shinso::shikai;
static_assert(offsetof(RE::ActiveEffect,magnitude)==0x78);
static_assert(offsetof(RE::MagicTarget::AddTargetData,postCreationCallback)==0x20);
static_assert(sizeof(RE::MagicTarget::IPostCreationModification)==8);
static_assert(offsetof(RE::NonActorMagicCaster,blameActor)==0x60);
struct ShikaiForms {RE::SpellItem* spell=nullptr;RE::EffectSetting* stagger=nullptr;RE::EffectSetting* damage=nullptr;RE::TESObjectACTI* marker=nullptr;};
std::array<ShikaiForms,2> shikaiForms;
struct ShikaiCast {
    std::uint32_t token=0,epoch=0;
    std::int64_t queued=0;
    RE::ActorHandle owner;
    RE::NiPointer<RE::TESObjectREFR> source;
    RE::ProjectileHandle projectile;
    RE::Projectile* identity=nullptr;
    ShikaiForms forms;
    RE::NiPoint3 origin,direction,pushOrigin;
    shikai::Claims claims;
    bool pending=true,dispatched=false,published=false;
};
std::mutex shikaiMutex;
// Process-lifetime list: never release retained game references from static CRT teardown
// after Skyrim has shut down (same pattern as bladeController).
auto& shikaiCasts=*new std::vector<std::shared_ptr<ShikaiCast>>;
std::uint32_t shikaiEpoch=1,shikaiToken=0;
std::atomic_bool shikaiHooks{false},shikaiProof{false},shikaiReady{false};
std::atomic<std::int64_t> shikaiProbePosted{0};
thread_local ShikaiCast* shikaiContext=nullptr;
thread_local std::string* shikaiTrace=nullptr;
thread_local bool shikaiServicing=false;
using ShikaiImpacts=bool(*)(RE::Projectile*);
using ShikaiAdd=bool(*)(RE::MagicTarget*,RE::MagicTarget::AddTargetData&);
ShikaiImpacts shikaiOriginalImpacts=nullptr;
ShikaiAdd shikaiOriginalActor=nullptr,shikaiOriginalCharacter=nullptr;
std::array<std::uintptr_t,3> shikaiSlots{},shikaiInstalled{};
LRESULT shikaiReceive(void*,HWND,UINT,WPARAM,LPARAM) noexcept;
blade::WindowEndpoint shikaiEndpoint{shikaiReceive,nullptr,"ShinsoNative.Shikai.v6.MessageOnly"};

bool shikaiChainIntact() noexcept {
    if(!shikaiHooks.load())return false;
    for(std::size_t i=0;i<shikaiSlots.size();++i)
        if(*reinterpret_cast<const std::uintptr_t*>(shikaiSlots[i])!=shikaiInstalled[i])return false;
    return true;
}
bool shikaiEligible(RE::Actor* actor,RE::Actor* caster) noexcept {
    return actor && actor!=caster && actor!=RE::PlayerCharacter::GetSingleton() && butoHasProcess(actor);
}
bool shikaiReaction(ShikaiCast& cast,RE::Actor* actor,RE::Actor* caster,bool blocking) {
    if(!shikaiEligible(actor,caster) || !cast.claims.valid())return false;
    const auto key=actor->GetHandle().native_handle();
    if(!cast.claims.claim(key))return false;
    const bool launch=shikai::launchable(actor->GetBaseActorValue(RE::ActorValue::kHealth),actor->GetLevel(),blocking);
    // Claim precedes issuance. A rejected/uncertain engine request is not replayed.
    return butoReact(actor,cast.pushOrigin,shikai::force,
        launch?buto::Reaction::knock:buto::Reaction::regularStagger);
}
void shikaiNearby(ShikaiCast& cast,RE::Actor* caster) {
    std::vector<RE::ActorHandle> seen;
    std::string detail;
    std::size_t invalid=0,self=0,ineligible=0,outside=0,blockingUnreadable=0,claimUnavailable=0,selected=0,issuedCount=0,omitted=0;
    float nearestOutside=-1.f;
    RE::FormID nearestOutsideID=0;
    auto* lists=RE::ProcessLists::GetSingleton();
    if(!lists){try{spdlog::info("ShikaiNearby cast={} status=no_process_lists",cast.token);}catch(...){}return;}
    const auto append=[&](RE::ActorHandle h) {
        if(std::find(seen.begin(),seen.end(),h)!=seen.end())return;
        seen.push_back(h);const auto actor=h.get();
        if(!actor){++invalid;return;}
        if(actor.get()==caster || actor.get()==RE::PlayerCharacter::GetSingleton()){++self;return;}
        if(!shikaiEligible(actor.get(),caster)){++ineligible;return;}
        const auto delta=actor->GetPosition()-cast.pushOrigin;
        const float distance=std::sqrt(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
        if(!shikai::inside(delta.x,delta.y,delta.z)){
            ++outside;
            if(std::isfinite(distance) && (nearestOutside<0.f || distance<nearestOutside)){
                nearestOutside=distance;nearestOutsideID=actor->GetFormID();
            }
            return;
        }
        bool checked=false;const bool blocking=butoBlocking(actor.get(),checked);
        if(!checked){++blockingUnreadable;return;}
        const auto contact=cast.claims.snapshot(h.native_handle(),blocking);
        if(!contact){++claimUnavailable;return;}
        ++selected;
        const bool issued=shikaiReaction(cast,actor.get(),caster,contact->blocking);
        if(issued)++issuedCount;
        try{
            if(detail.size()<8192)detail+=fmt::format(" {:08X}:distance={:.2f}:blocking={}:issued={}",actor->GetFormID(),distance,contact->blocking,issued);
            else ++omitted;
        }catch(...){++omitted;}
    };
    seen.reserve(lists->highActorHandles.size()+lists->middleHighActorHandles.size());
    for(const auto h:lists->highActorHandles)append(h);
    for(const auto h:lists->middleHighActorHandles)append(h);
    try{spdlog::info("ShikaiNearby cast={} force={} radius={} damage=0 center=root({:.2f},{:.2f},{:.2f}) seen={} invalid={} self={} ineligible={} outside={} blocking_unreadable={} claim_unavailable={} selected={} issued={} nearest_outside={:08X}:{:.2f} omitted={} targets=[{}]",
        cast.token,shikai::force,shikai::radius,cast.pushOrigin.x,cast.pushOrigin.y,cast.pushOrigin.z,seen.size(),invalid,self,ineligible,outside,blockingUnreadable,claimUnavailable,selected,issuedCount,nearestOutsideID,nearestOutside,omitted,detail);}catch(...){}
}
// Engine 558B51 calls this synchronously; native scaling after it multiplies the
// existing magnitude (540C30 -> 542EA0), rather than re-reading the shared form.
class ShikaiCreation final:public RE::MagicTarget::IPostCreationModification {
public:
    RE::MagicTarget::IPostCreationModification* previous=nullptr;
    RE::Effect* expectedEffect=nullptr;RE::MagicItem* expectedSpell=nullptr;RE::ActorHandle expectedCaster;
    bool halve=false,created=false;
    void ModifyActiveEffect(RE::ActiveEffect* effect) override {
        shikai::created(effect,[&](auto* value){if(previous)previous->ModifyActiveEffect(value);},halve,created,
            [&](auto* value){return value->effect==expectedEffect && value->spell==expectedSpell && value->caster==expectedCaster;});
    }
};
bool shikaiAdd(RE::MagicTarget* target,RE::MagicTarget::AddTargetData& data,ShikaiAdd original,std::uintptr_t caller) {
    auto* cast=shikaiContext;
    // Exact non-area projectile ApplySpell callsite; nested instant spells must
    // not inherit a projectile's identity merely because its scope is active.
    if(caller!=REL::Module::get().base()+0x552210 || !cast || !cast->claims.valid() || data.magicItem!=cast->forms.spell || !data.effect ||
        (data.effect->baseEffect!=cast->forms.stagger && data.effect->baseEffect!=cast->forms.damage))return original(target,data);
    const auto caster=cast->owner.get();auto* actor=target?target->GetTargetAsActor():nullptr;
    if(!caster || data.caster!=caster.get() || !shikaiEligible(actor,caster.get()))return original(target,data);
    const RE::NiPointer<RE::Actor> retainedActor{actor};
    bool checked=false;const bool blocking=butoBlocking(actor,checked);
    if(!checked)return original(target,data);
    const auto contact=cast->claims.snapshot(actor->GetHandle().native_handle(),blocking);
    if(!contact)return original(target,data);
    auto local=data;ShikaiCreation callback;callback.previous=data.postCreationCallback;
    callback.expectedEffect=data.effect;callback.expectedSpell=data.magicItem;callback.expectedCaster=cast->owner;
    callback.halve=contact->blocking && data.effect->baseEffect==cast->forms.damage;
    local.postCreationCallback=&callback;
    const auto entry=qpc();
    bool issued=false;
    const bool accepted=shikai::applyOnce([&]{
        const bool result=original(target,local);
        // Preserve any original/earlier adapter's output fields, without
        // letting our borrowed stack proxy escape through the caller's data.
        const auto previous=data.postCreationCallback;data=local;
        if(data.postCreationCallback==&callback)data.postCreationCallback=previous;
        return result;
    },callback.created,[&]{
        if(data.effect->baseEffect==cast->forms.stagger)
            issued=shikaiReaction(*cast,actor,caster.get(),contact->blocking);
    },data.effect->baseEffect==cast->forms.stagger);
    try{if(shikaiTrace && shikaiTrace->size()<65536)*shikaiTrace+=fmt::format(" {:08X}:effect={:08X}:entry={}:exit={}:blocking={}:accepted={}:created={}:half={}:issued={}",
        actor->GetFormID(),data.effect->baseEffect->GetFormID(),entry,qpc(),contact->blocking,accepted,callback.created,callback.halve,issued);}catch(...){}
    return accepted;
}
// Never retry original after an exception: it may already have accepted damage.
bool shikaiActorAdd(RE::MagicTarget* t,RE::MagicTarget::AddTargetData& d) noexcept {
    const auto caller=reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    try{return shikaiAdd(t,d,shikaiOriginalActor,caller);}catch(...){try{spdlog::error("ShikaiEffect exception_no_replay");}catch(...){}return false;}
}
bool shikaiCharacterAdd(RE::MagicTarget* t,RE::MagicTarget::AddTargetData& d) noexcept {
    const auto caller=reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    try{return shikaiAdd(t,d,shikaiOriginalCharacter,caller);}catch(...){try{spdlog::error("ShikaiEffect exception_no_replay");}catch(...){}return false;}
}
bool shikaiImpacts(RE::Projectile* projectile) noexcept {
    std::shared_ptr<ShikaiCast> cast;
    try {
        // Engine-owned borrowed projectile is valid in its own virtual call.
        std::lock_guard lock(shikaiMutex);
        for(const auto& candidate:shikaiCasts) {
            if(candidate->identity!=projectile || candidate->pending)continue;
            const auto held=candidate->projectile.get();
            if(held.get()==projectile && candidate->claims.valid() &&
                projectile->GetProjectileRuntimeData().spell==candidate->forms.spell &&
                candidate->source && projectile->GetProjectileRuntimeData().shooter.native_handle()==candidate->source->GetHandle().native_handle())cast=candidate;
            break;
        }
    }catch(...){}
    shikai::Scope<ShikaiCast> scope(shikaiContext,cast.get());
    std::string trace;
    shikai::Scope<std::string> traceScope(shikaiTrace,cast?&trace:nullptr);
    // Forward foreign and nested projectiles once, with a cleared scope.
    const auto entry=qpc();
    const bool result=shikaiOriginalImpacts(projectile);
    if(cast && !trace.empty()) {
        try{spdlog::info("ShikaiImpacts cast={} entry={} exit={} thread={} queue={} force=15 targets=[{}]",cast->token,entry,qpc(),GetCurrentThreadId(),RE::TaskQueueInterface::ShouldUseTaskQueue(),trace);}catch(...){}
    }
    return result;
}
void shikaiReset(const char* reason,bool ready) noexcept {
    try {
        shikaiReady.store(false);std::lock_guard lock(shikaiMutex);
        ++shikaiEpoch;
        for(const auto& cast:shikaiCasts)cast->claims.invalidate();
        const auto count=shikaiCasts.size();shikaiCasts.clear();shikaiReady.store(ready);
        spdlog::info("ShikaiReset reason={} discarded={} epoch={} actor_writes=0",reason,count,shikaiEpoch);
    }catch(...){}
}
void shikaiExecute(const std::shared_ptr<ShikaiCast>& cast) noexcept {
    const auto entry=qpc();const char* status="refused";
    RE::NiPointer<RE::Projectile> projectile;
    try {
        const auto actor=cast->owner.get();
        if(!bladeOnMain() || !shikaiProof.load() || !shikaiReady.load() || !shikaiChainIntact() ||
            !cast->claims.valid() || !actor || actor.get()!=RE::PlayerCharacter::GetSingleton() ||
            !butoHasProcess(actor.get()) || actor->IsBleedingOut() || actor->GetActorValue(RE::ActorValue::kHealth)<=0 ||
            !actor->GetParentCell() || !cast->source || cast->source->IsDeleted() || !cast->source->GetParentCell() ||
            bladeSeconds(entry-cast->queued)>2.)throw std::runtime_error("cast admission");
        if(auto* ui=RE::UI::GetSingleton();!ui || ui->GameIsPaused())throw std::runtime_error("paused");
        auto* sourceCaster=cast->source->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
        auto* nonActor=cast->source->extraList.GetByType<RE::NonActorMagicCaster>();
        const auto table=REL::Relocation<std::uintptr_t>{RE::VTABLE_NonActorMagicCaster[0]}.address();
        if(!sourceCaster || !nonActor || static_cast<RE::MagicCaster*>(nonActor)!=sourceCaster ||
            *reinterpret_cast<const std::uintptr_t*>(nonActor)!=table)throw std::runtime_error("nonactor caster");
        // Same private marker and exact handle assignment as vanilla
        // NonActorMagicCaster::CastSpellImmediate, 55FB53 (base subobject +10).
        // Never modify the player's persistent caster/dual-cast state.
        nonActor->blameActor=cast->owner;
        const auto aim=shikai::angles(cast->direction.x,cast->direction.y,cast->direction.z);
        RE::Projectile::ProjectileRot angle{};angle.x=aim.x;angle.z=aim.z;
        RE::Projectile::LaunchData data{actor.get(),cast->origin,angle,cast->forms.spell};
        data.shooter=cast->source.get();
        data.castingSource=sourceCaster->GetCastingSource();
        data.parentCell=cast->source->GetParentCell();
        data.deferInitialization=true;
        auto* manager=RE::Projectile::Manager::GetSingleton();if(!manager)throw std::runtime_error("manager");
        RE::ProjectileHandle handle;RE::Projectile::Launch(&handle,data);projectile=handle.get();
        if(!projectile || !projectile->As<RE::ConeProjectile>())throw std::runtime_error("no cone");
        {
            std::lock_guard lock(shikaiMutex);
            if(cast->epoch!=shikaiEpoch || !cast->claims.valid())throw std::runtime_error("stale");
            cast->projectile=handle;cast->identity=projectile.get();cast->pending=false;
        }
        cast->pushOrigin=actor->GetPosition();
        shikaiNearby(*cast,actor.get());
        // Mark uncertain publication before the first publishing engine call.
        // Exact ordinary deferred-launch tail: 776C39..776C50.
        cast->published=true;
        using Publish=void(*)(RE::Projectile::Manager*,RE::Projectile*);
        using Load=void(*)(RE::Projectile*);
        REL::Relocation<Publish>{REL::Offset(0x774BC0)}(manager,projectile.get());
        REL::Relocation<Load>{REL::Offset(0x780150)}(projectile.get());
        projectile->GetProjectileRuntimeData().flags.set(RE::Projectile::Flags::kAddedToManager);
        status="published";
        // Same release-sound call as the original NonActor immediate cast
        // (55FB89 -> 554FB0). Cosmetic failure cannot invalidate issued combat.
        try{
            // The immediate-cast path has currentSpell; direct launch does not.
            // Prepare explicitly so PlayReleaseSound need not infer it.
            sourceCaster->PrepareSound(RE::MagicSystem::SoundID::kRelease,cast->forms.spell);
            sourceCaster->PlayReleaseSound(cast->forms.spell);
            spdlog::info("ShikaiReleaseSound cast={} spell={:08X} explicit_prepare=true audibility=unverified",cast->token,cast->forms.spell->GetFormID());
        }catch(...){status="published_release_sound_failed";}
    }catch(...) {
        status=cast->published?"publication_uncertain_no_replay":"not_published_no_replay";
        cast->claims.invalidate();
        // No publication occurred: retire the native reference through its own
        // verified TESForm virtual. Never delete an uncertain published object.
        if(projectile && !cast->published){try{projectile->SetDelete(true);}catch(...){}}
        {std::lock_guard lock(shikaiMutex);cast->pending=false;}
    }
    try{spdlog::info("ShikaiCast cast={} epoch={} queued_qpc={} entry={} exit={} thread={} main={} projectile={:08X} status={} force=15 radius=250",cast->token,cast->epoch,cast->queued,entry,qpc(),GetCurrentThreadId(),bladeEngineMainThread(),projectile?projectile->GetFormID():0,status);}catch(...){}
}
LRESULT shikaiReceive(void*,HWND window,UINT message,WPARAM w,LPARAM l) noexcept {
    try {
        if(message==blade::probeMessage) {
            const bool proof=window==shikaiEndpoint.handle() && bladeOnMain() && shikaiEndpoint.owner()==bladeEngineMainThread();
            shikaiProof.store(proof);
            spdlog::info("ShikaiDeliverySelfCheck posted_qpc={} received_qpc={} thread={} main={} owner={} passed={}",shikaiProbePosted.load(),qpc(),GetCurrentThreadId(),bladeEngineMainThread(),shikaiEndpoint.owner(),proof);return 0;
        }
        if(message==blade::serviceMessage && window==shikaiEndpoint.handle()) {
            std::shared_ptr<ShikaiCast> cast;
            {std::lock_guard lock(shikaiMutex);
                if(static_cast<std::uint32_t>(l)!=shikaiEpoch)return 0;
                for(const auto& item:shikaiCasts)if(item->token==w && item->pending && !item->dispatched){cast=item;item->dispatched=true;break;}
            }
            if(cast) {
                if(shikaiServicing) {
                    cast->claims.invalidate();
                    {std::lock_guard lock(shikaiMutex);cast->pending=false;}
                    spdlog::warn("ShikaiCast cast={} status=reentrant_refused_no_replay",cast->token);
                }else {
                    struct Guard{Guard(){shikaiServicing=true;}~Guard(){shikaiServicing=false;}} guard;
                    shikaiExecute(cast);
                }
            }
            return 0;
        }
    }catch(...){}
    return DefWindowProcA(window,message,w,l);
}
bool shikaiInstall() noexcept {
    try {
        const auto cone=REL::Relocation<std::uintptr_t>{RE::VTABLE_ConeProjectile[0]}.address();
        const auto actor=REL::Relocation<std::uintptr_t>{RE::VTABLE_Actor[4]}.address();
        const auto character=REL::Relocation<std::uintptr_t>{RE::VTABLE_Character[4]}.address();
        shikaiSlots={cone+0xAD*sizeof(void*),actor+sizeof(void*),character+sizeof(void*)};
        shikaiInstalled={reinterpret_cast<std::uintptr_t>(&shikaiImpacts),reinterpret_cast<std::uintptr_t>(&shikaiActorAdd),reinterpret_cast<std::uintptr_t>(&shikaiCharacterAdd)};
        shikaiOriginalImpacts=*reinterpret_cast<ShikaiImpacts*>(shikaiSlots[0]);
        shikaiOriginalActor=*reinterpret_cast<ShikaiAdd*>(shikaiSlots[1]);
        shikaiOriginalCharacter=*reinterpret_cast<ShikaiAdd*>(shikaiSlots[2]);
        for(std::size_t i=0;i<shikaiSlots.size();++i) {
            const auto previous=*reinterpret_cast<std::uintptr_t*>(shikaiSlots[i]);
            if(!previous || previous==shikaiInstalled[i])return false;
            if(!REL::safe_write(shikaiSlots[i],&shikaiInstalled[i],sizeof(void*),&previous,sizeof(void*)))return false;
            spdlog::info("ShikaiVtable slot={} address={:X} chained_previous={:X}",i,shikaiSlots[i],previous);
        }
        return true;
    }catch(...){return false;}
}
std::int32_t shikaiCast(RE::StaticFunctionTag*,RE::Actor* owner,RE::SpellItem* spell,RE::TESObjectREFR* source,float x,float y,float z,float dx,float dy,float dz) noexcept {
    try {
        if(!owner || owner!=RE::PlayerCharacter::GetSingleton() || !shikaiReady.load() || !shikaiProof.load() || !shikaiChainIntact())return -1;
        const auto binding=std::find_if(shikaiForms.begin(),shikaiForms.end(),[&](const auto& f){return f.spell && f.spell==spell && f.stagger && f.damage;});
        if(binding==shikaiForms.end() || !source || source==owner || source->GetObjectReference()!=binding->marker || !::shinso::validOrigin(x,y,z))return -1;
        const float length=std::sqrt(dx*dx+dy*dy+dz*dz);if(!std::isfinite(length) || length<.0001f || length>1000)return -1;
        auto cast=std::make_shared<ShikaiCast>();cast->forms=*binding;cast->origin={x,y,z};cast->direction={dx/length,dy/length,dz/length};cast->owner=owner->GetHandle();cast->source.reset(source);cast->queued=qpc();
        std::lock_guard lock(shikaiMutex);
        std::erase_if(shikaiCasts,[](const auto& c){return !c->pending && (!c->claims.valid() || !c->projectile.get());});
        if(shikaiCasts.size()>=256 || shikaiToken>=0x7FFFFFFF)return -1;
        cast->token=++shikaiToken;cast->epoch=shikaiEpoch;shikaiCasts.push_back(cast);
        const auto posted=shikaiEndpoint.post({blade::MailKind::service,cast->token,{0,cast->epoch,0},cast->queued,0.,GetCurrentThreadId()});
        if(!posted.accepted){shikaiCasts.pop_back();return -1;}
        return static_cast<std::int32_t>(cast->token);
    }catch(...){return -1;}
}
void shikaiMessages(SKSE::MessagingInterface::Message* message) noexcept {
    bladeMessages(message);if(!message)return;
    try {
        using M=SKSE::MessagingInterface;
        if(message->type==M::kInputLoaded) {
            const auto result=shikaiEndpoint.create(bladeLoadMainThread.load());
            spdlog::info("ShikaiWindowBootstrap created={} thread={} error={}",result.accepted,GetCurrentThreadId(),result.error);
        }
        if(message->type==M::kDataLoaded) {
            auto* files=RE::TESDataHandler::GetSingleton();
            const std::array<const char*,2> names{"ShinsoJCE.esp","ShinsoPersonal.esp"};
            if(files)for(std::size_t i=0;i<names.size();++i)if(files->LookupModByName(names[i])) {
                auto& f=shikaiForms[i];f.spell=files->LookupForm<RE::SpellItem>(0x920,names[i]);
                f.stagger=files->LookupForm<RE::EffectSetting>(0x921,names[i]);f.damage=files->LookupForm<RE::EffectSetting>(0x922,names[i]);
                f.marker=files->LookupForm<RE::TESObjectACTI>(0x820,names[i]);
                if(!f.spell || f.spell->effects.size()!=2 || !f.stagger || !f.damage || !f.marker || f.spell->effects[0]->baseEffect!=f.stagger || f.spell->effects[1]->baseEffect!=f.damage)f={};
                if(f.spell) {
                    auto* av=f.spell->GetAVEffect();auto* projectile=files->LookupForm<RE::BGSProjectile>(0x876,names[i]);
                    if(!av || !projectile || av->data.projectileBase!=projectile || projectile->data.collisionRadius!=48.f)f={};
                }
            }
            const bool bindings=std::any_of(shikaiForms.begin(),shikaiForms.end(),[](const auto& f){return f.spell!=nullptr;});
            shikaiHooks.store(bindings && shikaiInstall());shikaiReady.store(shikaiHooks.load());
            shikaiProbePosted.store(qpc());
            const auto posted=shikaiEndpoint.post({blade::MailKind::probe,1,{},qpc(),0.,GetCurrentThreadId()});
            spdlog::info("ShikaiAdapter bindings={} hooks={} proof_posted={} plugin_info=22",bindings,shikaiHooks.load(),posted.accepted);
        }
        if(message->type==M::kPreLoadGame)shikaiReset("preload",false);
        if(message->type==M::kPostLoadGame || message->type==M::kNewGame)shikaiReset("postload_or_newgame",true);
    }catch(...){shikaiReady.store(false);}
}
void shikaiRevert(SKSE::SerializationInterface* api) noexcept {shikaiReset("revert",shikaiReady.load());bladeRevert(api);}
bool registerShikaiPapyrus(RE::BSScript::IVirtualMachine* vm) noexcept {
    try {using Cast=std::int32_t(*)(RE::StaticFunctionTag*,RE::Actor*,RE::SpellItem*,RE::TESObjectREFR*,float,float,float,float,float,float);
        if(!vm)return false;
        vm->RegisterFunction("ProcessShikaiCast","ShinsoNative",static_cast<Cast>(shikaiCast),false);return true;
    }catch(...){return false;}
}
