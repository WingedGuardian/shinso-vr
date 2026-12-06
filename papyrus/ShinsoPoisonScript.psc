Scriptname ShinsoPoisonScript extends ActiveMagicEffect

; Release diagnostics; keep false for normal play.
bool bShinsoDebug = false

int ticksRemaining

Event OnEffectStart(Actor Target, Actor Caster)
    if Target == Caster || Target.IsDead()
        return
    endif
    ticksRemaining = 10
    if bShinsoDebug
        Debug.Trace("[SHINSO] POISON applied to " + Target.GetDisplayName())
    endif
    RegisterForSingleUpdate(1.0)
EndEvent

Event OnUpdate()
    Actor theTarget = GetTargetActor()
    if theTarget && !theTarget.IsDead() && ticksRemaining > 0
        theTarget.DamageAV("Health", 10.0)
        ticksRemaining -= 1
        if bShinsoDebug
            Debug.Trace("[SHINSO] POISON tick on " + theTarget.GetDisplayName() + " (" + ticksRemaining + " remaining)")
        endif
        if ticksRemaining > 0
            RegisterForSingleUpdate(1.0)
        endif
    endif
EndEvent
