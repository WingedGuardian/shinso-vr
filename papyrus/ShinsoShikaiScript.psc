Scriptname ShinsoShikaiScript extends ActiveMagicEffect

; Release diagnostics; keep false for normal play.
bool bShinsoDebug = false

import Utility

GlobalVariable Property ShinsoLock auto
GlobalVariable Property ShinsoBankaiActive auto
Sound Property ShikaiBlastSound auto

Event OnEffectStart(Actor Target, Actor Caster)
    if ShinsoBankaiActive.GetValue() != 0
        Debug.Notification("Cannot use during Bankai!")
        return
    endif
    ; Interrupt recovery (entry-reset, 2026-07-01): ShinsoLock is only ever held by Shikai, and only
    ; for the ~6s of an active cast (SetDontMove'd throughout). If we reach a FRESH cast with the lock
    ; already set, it's almost certainly STALE — a prior cast whose script stack was dropped by a
    ; mid-sequence save/load, leaving the player SetDontMove-frozen with the mod stuck. Clear it +
    ; release movement + restore the blade to rest, then continue — so re-casting Shikai un-sticks the
    ; player. No OnEffectFinish net because the effect is Duration 0 (it would fire at t~0, mid-sequence).
    ; Tradeoff: double-casting within the ~6s window resets the first cast mid-flight (minor, non-breaking).
    if ShinsoLock.GetValue() != 0
        Caster.SetDontMove(false)
        NetImmerse.SetNodeScale(Caster, "ShinsoBladeX", 0.0001, false)
        NetImmerse.SetNodeScale(Caster, "ShinsoBlade", 1.0, false)
        Caster.QueueNiNodeUpdate()
        ShinsoLock.SetValue(0)
    endif

    ; === Variant detection (public plumbing) ===
    ; This is the DE-SCAFFOLDED public twin of ShinsoPersonalShikaiScript — behaviorally one-to-one,
    ; differing only by Scriptname + resolving own-plugin records from the public ESP (ShinsoJCE.esp)
    ; instead of the hardcoded dev "ShinsoPersonal.esp". Probe 0x860; every own-plugin GetFormFromFile
    ; below targets pluginName. (Mirrors ShinsoBankaiProtoScript / ShinsoQuestScript detection.)
    string pluginName = "ShinsoJCE.esp"

    Weapon sealedWeapon   = Game.GetFormFromFile(0x000860, pluginName) as Weapon
    Weapon extendedWeapon = Game.GetFormFromFile(0x000861, pluginName) as Weapon
    Weapon equipped = Caster.GetEquippedWeapon(false)
    if equipped != sealedWeapon && equipped != extendedWeapon
        Debug.Notification("Shinso must be equipped!")
        return
    endif

    ; Resolve custom Shikai sounds (mirrors Bankai pattern in ShinsoBankaiProtoScript)
    Sound shikaiVoice  = Game.GetFormFromFile(0x000887, pluginName) as Sound
    Sound shikaiVoice2 = Game.GetFormFromFile(0x00088E, pluginName) as Sound
    Sound shikaiCast   = Game.GetFormFromFile(0x000889, pluginName) as Sound

    Activator castMarker = Game.GetFormFromFile(0x000820, pluginName) as Activator
    Spell blastSpell     = Game.GetFormFromFile(0x000875, pluginName) as Spell
    if castMarker == None || blastSpell == None
        Debug.Trace("[SHINSO] Missing Shikai blast/marker; cast aborted before movement lock")
        return
    endif

    ; Resolve optional delivery before the voice/charge, not at the firing moment.
    Spell managedBlast = None
    if SKSE.GetPluginVersion("ShinsoNative") >= 13
        managedBlast = Game.GetFormFromFile(0x000920, pluginName) as Spell
    endif

    ShinsoLock.SetValue(1)
    ; (No notification — the Bleach voice line plays the call out audibly.)
    ; Cast SFX (Shinso charge) fires at activation so it underlays the full voice line + blast.
    if shikaiCast != None
        shikaiCast.Play(Caster)
    endif
    if shikaiVoice != None
        shikaiVoice.Play(Caster)
    endif

    ; Immobilize via SetDontMove ALONE (NOT DisablePlayerControls) so NPCs keep ATTACKING during the charge.
    ; The old "SetDontMove freezes VRIK weapon-bone tracking" claim was WRONG (verified 2026-06-22b): Buto reads
    ; the WEAPON node correctly ~2s INTO SetDontMove, and Shikai's aim read below is the same one-time snapshot
    ; ~2.69s in → the bone tracks live under SetDontMove. (If the beam ever aims wrong, revert to DisablePlayerControls.)
    Caster.SetDontMove(true)

    ; "Ikorose" (0.84s) ends ~0.84s in; play "Shinso" (0.87s) at t≈1.89s (+0.2s per user 2026-07-03 —
    ; second voice was coming in a touch early; this restores the intended spacing).
    Wait(1.89)
    if shikaiVoice2 != None
        shikaiVoice2.Play(Caster)
    endif
    ; Let "Shinso" finish (0.87s) before the blast fires.
    Wait(1.0)

    ; WEAPON bone now reflects actual VR controller direction (animation graph was running)
    float[] rotMat = new float[9]
    bool gotRot = NetImmerse.GetNodeWorldRotationMatrix(Caster, "WEAPON", rotMat, false)
    float dirX = 0.0
    float dirY = 1.0
    float dirZ = 0.0
    if gotRot
        dirX = rotMat[1]
        dirY = rotMat[4]
        dirZ = rotMat[7]
    endif
    float origX = NetImmerse.GetNodeWorldPositionX(Caster, "WEAPON", false)
    float origY = NetImmerse.GetNodeWorldPositionY(Caster, "WEAPON", false)
    float origZ = NetImmerse.GetNodeWorldPositionZ(Caster, "WEAPON", false)

    ; Normalize the actual sword line; never fire from a missing/nonfinite pose.
    float bodyX = Caster.GetPositionX()
    float bodyY = Caster.GetPositionY()
    float feetZ = Caster.GetPositionZ()
    float poseFinite = (origX - origX) + (origY - origY) + (origZ - origZ) + (dirX - dirX) + (dirY - dirY) + (dirZ - dirZ) + (bodyX - bodyX) + (bodyY - bodyY) + (feetZ - feetZ)
    float directionLength = Math.Sqrt(dirX * dirX + dirY * dirY + dirZ * dirZ)
    if !gotRot || !(poseFinite > -1.0 && poseFinite < 1.0) || !(directionLength > 0.0001 && directionLength < 1000.0)
        Debug.Trace("[SHINSO] Invalid Shikai weapon/body pose; releasing movement lock")
        CleanupCast(Caster, None, None)
        return
    endif
    dirX /= directionLength
    dirY /= directionLength
    dirZ /= directionLength
    ; Closer-origin trial: 50u ahead of the weapon, preserving sword direction.
    ; Player effect exclusions remain. Low weapon poses do not cancel the cast.
    ; Keep the actual sword direction and existing 50u launch offset.
    float sourceX = origX + dirX * 50.0
    float sourceY = origY + dirY * 50.0
    float sourceZ = origZ + dirZ * 50.0

    if bShinsoDebug
        Debug.Trace("[SHINSO] Weapon dir: X=" + dirX + " Y=" + dirY + " Z=" + dirZ + " gotRot=" + gotRot)
    endif

    ; === PREPARE SHIKAI EXTENDING BLADE v2 (length-only matrix stretch on the HELD weapon, 2026-06-10) ===
    ; 1stpersonShinsoBlade.nif is now split into: hilt ('1stPersonAkaviriKatana:0', stays put),
    ; 'ShinsoBlade' (normal cyan, visible at rest), 'ShinsoBladeX' (white emissive x30 cloned from
    ; the Bankai extended blade, hidden at rest via baked scale 0.0001, re-originated so local Y=0
    ; is the blade BASE -> the matrix stretch grows it out of the hilt). Sequence: hide normal
    ; blade, show X blade, step its matrix col1 (length) to ~x100 (~5000u) with a slight x1.2
    ; width gain, hold, retract, restore. Per-axis matrix = length-only; NOT uniform scaling.
    ; The matrix does NOT persist across save/load/re-equip, and we ALWAYS restore at the end.
    bool hasNB = NetImmerse.HasNode(Caster, "ShinsoBlade", false)
    bool hasXB = NetImmerse.HasNode(Caster, "ShinsoBladeX", false)
    if bShinsoDebug
        Debug.Trace("[SHINSO EXT] ShinsoBlade=" + hasNB + " ShinsoBladeX=" + hasXB)
    endif
    float[] mb = new float[9]
    bool bladeReady = hasNB && hasXB && NetImmerse.GetNodeLocalRotationMatrix(Caster, "ShinsoBladeX", mb, false)
    ; base (identity-ish) matrix captured in mb; work array mw gets scaled copies
    float[] mw = new float[9]
    float extLen = 141.0    ; TUNABLE — peak length mult; 141 x 43.7u blade ~= 6160u = true +25% over the old ~4949u (threshold raise shortened the blade, so 125 only netted +10%)
    float extWid = 1.0      ; thin, length-only stretch — Shinso is a SLENDER blade. The edge-padding
    float extThick = 1.0    ; (was extWid 1.1 / extThick 2.0) is no longer needed: the clean plane-cut
                ; split fixed the base-tearing at the source, so the edge renders thin without
                ; faking body. TUNABLE — only raise if the slim edge ever thins out again.
    int nGrow = 5       ; TUNABLE — extend steps (8->5 = ~1/3 faster extend, 2026-06-14; Wait floor caps step time so fewer steps = faster). Independent of nShrink.
    int nShrink = 5     ; TUNABLE — retract steps (user: retract speed is good, leave it)

    ; === FIRE BLAST via two-marker RemoteCast ===
    ; DamageMarker now has no model, so placed enabled with no visual flash.
    ; Markers kept alive through Wait(1.0) so the cast sound completes before deletion.
    ObjectReference sourceRef = None
    ObjectReference targetRef = None
    if castMarker != None && blastSpell != None
        sourceRef = Caster.PlaceAtMe(castMarker, 1, false, false)
        targetRef = Caster.PlaceAtMe(castMarker, 1, false, true)
        if sourceRef == None || targetRef == None
            Debug.Trace("[SHINSO] Shikai marker placement failed; releasing owned movement lock")
            CleanupCast(Caster, sourceRef, targetRef)
            return
        endif
        sourceRef.SetPosition(sourceX, sourceY, sourceZ)
        targetRef.SetPosition(sourceX + dirX * 10000.0, sourceY + dirY * 10000.0, sourceZ + dirZ * 10000.0)

        if bladeReady
            NetImmerse.SetNodeScale(Caster, "ShinsoBlade", 0.0001, false)
            NetImmerse.SetNodeScale(Caster, "ShinsoBladeX", 1.0, false)
            float firstStep = 1.0 / nGrow
            ApplyBladeMatrix(Caster, mb, mw, 1.0 + (extLen - 1.0) * firstStep, 1.0 + (extWid - 1.0) * firstStep, 1.0 + (extThick - 1.0) * firstStep)
        endif
        if bShinsoDebug
            Debug.Trace("[SHINSO CAST FORWARD] requesting RemoteCast source=" + sourceRef + " xyz=" + sourceX + "," + sourceY + "," + sourceZ + " forwardOffset=50")
        endif
        ; Native receipt is immutable to this projectile. Never replay an accepted queue.
        int nativeReceipt = -1
        if managedBlast != None
            nativeReceipt = ShinsoNative.ProcessShikaiCast(Caster, managedBlast, sourceRef, sourceX, sourceY, sourceZ, dirX, dirY, dirZ)
        endif
        if nativeReceipt <= 0
            blastSpell.RemoteCast(sourceRef, Caster, targetRef)
        endif
        if bShinsoDebug
            Debug.Trace("[SHINSO CAST DELIVERY] nativeReceipt=" + nativeReceipt + " legacyFallback=" + (nativeReceipt <= 0))
        endif

        ; Vanilla shockwave layer at the moment of the blast, attenuated to 63.75% (15% below the previous volume).
        ; (Custom cast SFX already started at activation — see top of event.)
        if ShikaiBlastSound != None
            int blastInstanceID = ShikaiBlastSound.Play(Caster)
            Sound.SetInstanceVolume(blastInstanceID, 0.6375)
            if bShinsoDebug
                Debug.Trace("[SHINSO BLAST AUDIO] sound=" + ShikaiBlastSound + " instance=" + blastInstanceID + " volume=0.6375 audibility=unverified")
            endif
        else
            Debug.Trace("[SHINSO BLAST AUDIO] missing ShikaiBlastSound property")
        endif
    endif

    Caster.CreateDetectionEvent(Caster, 100)

    ; Continue the same growth/hold/retraction without any scene-wide scan.
    if bladeReady
        int stp = 1
        while stp < nGrow
            Wait(0.05)
            stp += 1
            float tG = (stp as float) / nGrow
            ApplyBladeMatrix(Caster, mb, mw, 1.0 + (extLen - 1.0) * tG, 1.0 + (extWid - 1.0) * tG, 1.0 + (extThick - 1.0) * tG)
        endwhile
        Wait(0.05)
        if bShinsoDebug
            Debug.Trace("[SHINSO EXT] extended to x" + extLen)
        endif
        Wait(1.5)   ; hold at full length
        stp = nShrink
        while stp > 0
            stp -= 1
            float tS = (stp as float) / nShrink
            ApplyBladeMatrix(Caster, mb, mw, 1.0 + (extLen - 1.0) * tS, 1.0 + (extWid - 1.0) * tS, 1.0 + (extThick - 1.0) * tS)
            Wait(0.04)
        endwhile
        ; restore rest state: X blade hidden + identity, normal blade visible (MANDATORY)
        NetImmerse.SetNodeLocalRotationMatrix(Caster, "ShinsoBladeX", mb, false)
        NetImmerse.SetNodeScale(Caster, "ShinsoBladeX", 0.0001, false)
        NetImmerse.SetNodeScale(Caster, "ShinsoBlade", 1.0, false)
        Caster.QueueNiNodeUpdate()
        Wait(0.5)   ; small tail so the blast projectile finishes before marker cleanup
    else
        Debug.Trace("[SHINSO EXT] blade nodes not reachable — skipping extend visual")
        Wait(2.5)
    endif

    CleanupCast(Caster, sourceRef, targetRef)
EndEvent

Function CleanupCast(Actor Caster, ObjectReference sourceRef, ObjectReference targetRef)
    if sourceRef != None
        sourceRef.Disable()
        sourceRef.Delete()
    endif
    if targetRef != None
        targetRef.Disable()
        targetRef.Delete()
    endif

    Caster.SetDontMove(false)   ; release (SetDontMove alone now — no DisablePlayerControls)
    ShinsoLock.SetValue(0)
EndFunction

; Scale the X-blade's base matrix per-axis and apply it: column 1 (indices 1,4,7 = local +Y,
; the blade length axis) x sLen; columns 0 and 2 (width/thickness) x sWid. The engine applies
; non-orthonormal matrices verbatim (confirmed in-game 2026-06-10) -> true length-only stretch.
Function ApplyBladeMatrix(Actor akCaster, float[] base, float[] work, float sLen, float sWid, float sThick)
    work[0] = base[0] * sWid    ; col 0 = local X = face WIDTH
    work[3] = base[3] * sWid
    work[6] = base[6] * sWid
    work[1] = base[1] * sLen    ; col 1 = local Y = LENGTH
    work[4] = base[4] * sLen
    work[7] = base[7] * sLen
    work[2] = base[2] * sThick  ; col 2 = local Z = THICKNESS (the thin ~0.78u dimension; Bankai-like body)
    work[5] = base[5] * sThick
    work[8] = base[8] * sThick
    NetImmerse.SetNodeLocalRotationMatrix(akCaster, "ShinsoBladeX", work, false)
    akCaster.QueueNiNodeUpdate()
EndFunction

; Papyrus Math has no Atan2 — implement it (degrees, since Math.Atan returns degrees) with
; full quadrant handling so yaw is correct regardless of which way the player faces.
float Function Atan2Deg(float y, float x)
    if x > 0.0
        return Math.Atan(y / x)
    elseif x < 0.0
        if y >= 0.0
            return Math.Atan(y / x) + 180.0
        else
            return Math.Atan(y / x) - 180.0
        endif
    else
        if y > 0.0
            return 90.0
        elseif y < 0.0
            return -90.0
        else
            return 0.0
        endif
    endif
EndFunction
