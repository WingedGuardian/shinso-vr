Scriptname ShinsoDamageScript extends ActiveMagicEffect

; Cached forms — resolved once per MGEF instance instead of on every hit
; (CLAUDE.md prohibits per-hit GetFormFromFile in hot paths)
Spell m_bleedSpell
MagicEffect m_bleedMGEF
Spell m_cooldownSpell
bool m_formsResolved = false
Keyword m_actorTypeAnimal

; Debug-trace master switch. OFF by default to cut Papyrus latency (per-hit traces).
; Routed through DTrace(); flip to true to re-arm. Notifications are not gated.
bool Property bShinsoDebug = false Auto

Function DTrace(string s)
    if bShinsoDebug
        Debug.Trace(s)
    endif
EndFunction

Function ResolveFormsOnce()
    if m_formsResolved
        return
    endif
    ; This public script owns records in the sole public plugin.
    string pluginName = "ShinsoJCE.esp"

    m_bleedSpell    = Game.GetFormFromFile(0x000871, pluginName) as Spell
    m_bleedMGEF     = Game.GetFormFromFile(0x0C367A, "Skyrim.esm") as MagicEffect
    m_cooldownSpell = Game.GetFormFromFile(0x000879, pluginName) as Spell
    m_actorTypeAnimal = Game.GetForm(0x00013798) as Keyword
    m_formsResolved = true
EndFunction

Event OnEffectStart(Actor Target, Actor Caster)
    ; TEMP DIAG — confirm whether this capsule MGEF fires at all on PLANCK hits.
    ; DTrace("[SHINSO DMG] OnEffectStart ENTERED — Target=" + Target + " Caster=" + Caster)
    if Target == Caster || Target.IsDead() || Target == Game.GetPlayer()
        ; DTrace("[SHINSO DMG] early-return (Target==Caster / dead / player)")
        return
    endif

    ; Base form has SetEnchantment(None) applied at Bankai start, so this MGEF
    ; only fires when the extended form connects — no trigger-state check needed.
    ; Asymmetric cooldown: capsule does NOT check the cooldown (every contact damages,
    ; rate-limited naturally by physical swing rate) but DOES stamp it at the end so
    ; the script-side scan won't pile on extra hits within the cooldown window.

    ; === INITIAL HIT: 100 damage ===
    Target.DamageActorValue("Health", 100.0)

    if Target.IsDead()
        return
    endif

    ; === LEVEL-BASED TIER ===
    float ratio = Target.GetLevel() as float / Caster.GetLevel() as float
    bool isWeak   = ratio < 0.5
    bool isStrong = ratio >= 0.8

    ; === TIER KNOCKBACK (blocking matters only for non-weak, non-immune targets) ===
    float baseHP = Target.GetBaseActorValue("Health")
    bool isImmune = baseHP >= 1500.0 || Target.GetLevel() >= 80
    ResolveFormsOnce()
    bool isBlocking = false
    if !isWeak && !isImmune && m_actorTypeAnimal != None && !Target.GetRace().HasKeyword(m_actorTypeAnimal)
        isBlocking = Target.GetAnimationVariableBool("IsBlocking")
    endif

    ; DTrace("[SHINSO DMG] OnEffectStart - isImmune=" + isImmune + " isWeak=" + isWeak + " isStrong=" + isStrong)

    if !isImmune
        if isWeak
            Caster.PushActorAway(Target, 5.0)
        elseif !isStrong
            if !isBlocking
                Caster.PushActorAway(Target, 3.0)
            else
                Caster.PushActorAway(Target, 1.5)
            endif
        else
            if !isBlocking
                Caster.PushActorAway(Target, 1.1)
            endif
        endif
    endif

    ; === VANILLA-ALIGNED BLEED (per-hit, vanilla 5s gating via HasMagicEffect) ===
    if m_bleedSpell != None && m_bleedMGEF != None && !Target.HasMagicEffect(m_bleedMGEF)
        m_bleedSpell.Cast(Caster, Target)
    endif

    ; === First-engagement combat setup (one-time per target) ===
    if !Target.IsInCombat()
        Caster.CreateDetectionEvent(Caster, 3)
        Target.StartCombat(Caster)
        Target.EvaluatePackage()
    endif

    ; === STAMP COOLDOWN MARKER on target (shared bucket with proto-script DoPiercingScan) ===
    if m_cooldownSpell != None
        m_cooldownSpell.Cast(Caster, Target)
    endif
EndEvent
