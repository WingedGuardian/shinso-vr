Scriptname ShinsoQuestScript extends Quest

Spell Property ShinsoShikaiPower auto
Spell Property ShinsoBankaiProtoPower auto
MagicEffect Property ShinsoBankaiProtoMGEF auto  ; host Bankai effect (0x833) — "is Bankai live?" signal

; === Level-gated unlocks (2026-07-02; sealed weapon gated @2 on 2026-07-08, user) — see ShinsoPersonalQuestScript ===
; Sealed Shinso granted @2 (was on-start/L1); POWERS gated: Shikai @15, Bankai @30 (blocking popups); Buto @40,
; Korose @50 (toasts; the sub-power SPELLs are granted in-Bankai, gated there). Self-terminating watch.
bool gaveShinso  = false
bool shownShikai = false
bool shownBankai = false
bool shownButo   = false
bool shownKorose = false

Event OnInit()
    ; (ANDR Papyrus Extender version-check removed 2026-07-04 — it was a dev diagnostic and the mod's
    ; ONLY ANDR usage; removing it drops a whole dependency from the public requirements.)
    Actor player = Game.GetPlayer()

    ; Sole public variant; Personal has separate scripts.
    string pluginName = "ShinsoJCE.esp"

    ; Sealed Shinso is now granted at LEVEL 2 (moved to CheckPowerUnlocks 2026-07-08, user) — NOT on start.

    ; Remove dead-trial weapon left over from previous test sessions (0x862 extended form).
    Form bankaiExt = Game.GetFormFromFile(0x000862, pluginName)
    if bankaiExt
        player.RemoveItem(bankaiExt, 999, true, None)
    endif

    Debug.Notification("Shinso: ready")
    Debug.Trace("[SHINSO] Quest init complete")

    CheckPowerUnlocks()
EndEvent

Event OnUpdate()
    CheckPowerUnlocks()
EndEvent

Function CheckPowerUnlocks()
    Actor player = Game.GetPlayer()
    int lvl = player.GetLevel()

    ; --- Sealed Shinso @ 2 (user 2026-07-08: grant at level 2, not on start/L1) ---
    if lvl >= 2 && !gaveShinso
        string pn = "ShinsoJCE.esp"
        Form sealed = Game.GetFormFromFile(0x000860, pn)
        if sealed && player.GetItemCount(sealed) == 0
            player.AddItem(sealed, 1, true)
        endif
        ; Confirm the grant before retiring this part of the watch.
        gaveShinso = sealed != None && player.GetItemCount(sealed) > 0
    endif

    ; === Strip the JCE-VR forced player-power (2026-07-06) ===
    ; Requiring the "Judgement Cut End - ap05's Remake.esp" master means JCE_Install's PlayerRef alias
    ; FORCE-grants the player its standalone Lesser Power 0x8BC "Judgement Cut End" (a near-duplicate of
    ; Shinso's Bankai flourish). Shinso fires the JCE flourish INTERNALLY via cachedJCEPower.Cast() — which
    ; does NOT require the player to KNOW the spell — so we remove it so the player only ever sees Shinso's
    ; own powers. Alias-forced grants can re-apply, so this is checked EVERY tick (and the watch is kept
    ; armed below while the power is still present). Soft ref: None-guarded if JCE isn't loaded.
    Spell jcePower = Game.GetFormFromFile(0x0008BC, "Judgement Cut End - ap05's Remake.esp") as Spell
    bool removedJCE = jcePower != None && player.HasSpell(jcePower)
    if removedJCE
        player.RemoveSpell(jcePower)
    endif

    bool bankaiLive = ShinsoBankaiProtoMGEF != None && player.HasMagicEffect(ShinsoBankaiProtoMGEF)

    ; --- Shikai @ 15 (blocking popup) ---
    if lvl >= 15
        if !player.HasSpell(ShinsoShikaiPower) && !bankaiLive
            player.AddSpell(ShinsoShikaiPower)
        endif
        if !shownShikai
            shownShikai = true
            Debug.MessageBox("Your Zanpakuto answers your growing strength. Shikai awakened. Command it with the power Ikorose, Shinso!")
        endif
    endif

    ; --- Bankai @ 30 (blocking popup) ---
    if lvl >= 30
        if !player.HasSpell(ShinsoBankaiProtoPower) && !bankaiLive
            player.AddSpell(ShinsoBankaiProtoPower)
        endif
        if !shownBankai
            shownBankai = true
            Debug.MessageBox("You have mastered your Zanpakuto. Bankai unlocked: Kamishini no Yari.")
        endif
    endif

    ; --- Buto Renjin @ 40 (one-time toast; spell granted in-Bankai, gated there) ---
    if lvl >= 40 && !shownButo
        shownButo = true
        Debug.Notification("Bankai technique unlocked: Buto Renjin (use during Bankai).")
    endif

    ; --- Korose @ 50 (one-time toast) ---
    if lvl >= 50 && !shownKorose
        shownKorose = true
        Debug.Notification("Bankai technique unlocked: Korose (use during Bankai).")
    endif

    ; Self-terminate: keep the watch alive while an unlock is still pending OR the JCE forced power is
    ; still present (so the strip above keeps catching an alias re-grant instead of the watch dying with
    ; the power still on the player). Terminates once all four are shown AND the JCE power is gone.
    ; Announcement flags are not proof of a successful grant. Bankai can
    ; intentionally suppress it; keep retrying until the spell is actually known.
    bool grantPending = false
    if lvl >= 15
        grantPending = ShinsoShikaiPower == None || !player.HasSpell(ShinsoShikaiPower)
    endif
    if lvl >= 30
        grantPending = grantPending || ShinsoBankaiProtoPower == None || !player.HasSpell(ShinsoBankaiProtoPower)
    endif
    ; One follow-up after removing JCE catches an immediate alias regrant. This
    ; remains a finite unlock watch, not a promise to monitor arbitrary later mods.
    if !gaveShinso || !shownShikai || !shownBankai || !shownButo || !shownKorose || grantPending || removedJCE || (jcePower != None && player.HasSpell(jcePower))
        RegisterForSingleUpdate(15.0)
    endif
EndFunction
