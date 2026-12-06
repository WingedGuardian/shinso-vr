Scriptname ShinsoShikaiNativeHitScript extends ActiveMagicEffect

; Release diagnostics; keep false for normal play.
bool bShinsoDebug = false

; Managed projectile: combat and push are native; this callback keeps cosmetics and legacy aggro only.
; Compatible properties retain the cloned bindings; PushForce is unused here.
int Property PushForce = 15 Auto
float Property LaunchHealthLimit = 800.0 Auto
int Property LaunchLevelLimit = 80 Auto
float Property UnblockedBonusDamage = 125.0 Auto
Keyword Property ActorTypeAnimal Auto
ImpactDataSet Property BloodImpact Auto
Sound Property HitSound Auto

Event OnEffectStart(Actor Target, Actor Caster)
    if bShinsoDebug
        Debug.Trace("[SHINSO NATIVE COSMETICS] callback target=" + Target + " caster=" + Caster)
    endif
    if Target == None || Caster == None || Target == Caster || Target.IsDead()
        return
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
