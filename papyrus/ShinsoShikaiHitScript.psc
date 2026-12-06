Scriptname ShinsoShikaiHitScript extends ActiveMagicEffect

; Recovery candidate: native250 damage, original800/80 launch limits.
; Blocking-specific damage/launch changes temporarily disabled. Native
; IsBlocking remains absent. Keep newer properties for binding compatibility.
int Property PushForce = 15 Auto
float Property LaunchHealthLimit = 800.0 Auto
int Property LaunchLevelLimit = 80 Auto
float Property UnblockedBonusDamage = 125.0 Auto
Keyword Property ActorTypeAnimal Auto
ImpactDataSet Property BloodImpact Auto
Sound Property HitSound Auto
bool bShinsoDebug = false

Event OnEffectStart(Actor Target, Actor Caster)
    if bShinsoDebug
        Debug.Trace("[SHINSO HIT RECOVERY] callback target=" + Target + " caster=" + Caster)
    endif
    if Target == None || Caster == None || Target == Caster || Target.IsDead()
        return
    endif
    if Target.GetBaseActorValue("Health") < LaunchHealthLimit && Target.GetLevel() < LaunchLevelLimit
        Caster.PushActorAway(Target, PushForce)
    endif

    ; Damage can kill a target while native calls yield. Never start combat on
    ; a dead actor, and do not duplicate the scene scan's second knockback.
    if Target.IsDead()
        return
    endif
    if !Target.IsInCombat()
        Target.SendAssaultAlarm()
        if !Target.IsDead()
            Target.StartCombat(Caster)
            Target.EvaluatePackage()
        endif
    endif
    if BloodImpact != None
        Target.PlayImpactEffect(BloodImpact, "NPC Spine2 [Spn2]", Utility.RandomFloat(-1.0, 1.0), Utility.RandomFloat(-1.0, 1.0), -0.3, 96.0, false, false)
    endif
    if HitSound != None
        HitSound.Play(Target)
    endif
EndEvent
