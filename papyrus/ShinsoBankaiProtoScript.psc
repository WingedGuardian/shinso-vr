Scriptname ShinsoBankaiProtoScript extends ActiveMagicEffect

import Utility

GlobalVariable Property ShinsoBankaiActive auto
GlobalVariable Property ShinsoLock auto

; === Variant detection (public plumbing) ===
; This is the DE-SCAFFOLDED public twin of ShinsoPersonalBankaiProtoScript — behaviorally one-to-one,
; differing only by Scriptname, resolving own-plugin records from the public ESP instead of the hardcoded
; dev "ShinsoPersonal.esp", the baked JCE-knock force (globals absent from public), and no-op'd dev diag.
; Module-level so OnUpdate/DoCleanup/etc. resolve the right plugin between firings; probed in OnEffectStart.
string pluginName = "ShinsoJCE.esp"

; Debug-trace master switch. OFF by default to cut Papyrus latency — every Debug.Trace
; below is routed through DTrace() and suppressed unless this is true. Player-facing
; Debug.Notification calls are NOT gated. Flip to true (console/MCM/ESP) to re-arm tracing.
bool Property bShinsoDebug = false Auto

; Gated trace wrapper — no-op unless bShinsoDebug. Keeps call sites terse. Gate RESTORED 2026-06-18
; (was bypassed 2026-06-13 for the VM-freeze diag, which spammed Papyrus.0/1.log). bShinsoDebug is saved
; false on existing saves; flip via console/MCM/ESP to re-arm tracing.
Function DTrace(string s)
    if bShinsoDebug
        Debug.Trace(s)
    endif
EndFunction

; TEMP file-logger (2026-06-28 JCE diagnostic) — Debug.Trace is suppressed on this install (SkyrimVR.ini
; bEnableTrace=0), so write to a real file via PapyrusUtil (timestamped). STRIP with the [JCE2] calls once diagnosed.
Function JDiag(string s)
    ; [DESCAFFOLD 2026-07-06] public cut — dev disk-logging DISABLED (was _CLAUDE_OUTPUT/jce_diag.log).
    ; Body no-op'd (never deleted, per standing rule); the 14 JDiag() call sites are left in place calling this no-op.
    ; MiscUtil.WriteToFile("_CLAUDE_OUTPUT/jce_diag.log", s + "\n", true, true)
EndFunction

; Piercing beam parameters — TWO-PART detection, combined per enemy each tick:
;  (1) NARROW POLE down the blade's current axis — ALWAYS on while extended. This is
;      the precise "point the tip at it and it dies" pierce; fires whether holding
;      still, slow-aiming, or swinging. Tight, so slow aim never sprays off-axis.
;  (2) SWEPT WEDGE — the wide arc the blade swept since last tick, added ONLY while
;      swinging fast enough (deadzone). Catches enemies a fast swing rotates "over"
;      between the ~0.26s samples; intentionally wide because a fast swing is.
; An enemy hit by either counts (per-target cooldown stops pole+wedge double-hits).
; Engine collision owns close range; this script owns past the engine's ~1500 cap.
float beamRange = 100000.0
; --- (1) narrow pole (always on) ---
float poleRadiusFloor = 50.0      ; pole half-width FLOOR (close range) -> 100u diameter (user 2026-06-20)
float poleRadiusBase = 15.0       ; pole half-width BASE/intercept: poleR = clamp(15 + dist*0.03, 50, 150).
                                  ; Clean line through your points: 100u dia close, 120@1500, 150@2000,
                                  ; 210@3000, 300 cap (hits 300 at 4500u). (user 2026-06-20)
float poleSlope = 0.03            ; pole half-width growth per unit dist. base+slope tuned to hit 150u dia @1500u
                                  ; (75r) and 180u dia @2000u (90r) — widens the MID-range hold-cylinder where
                                  ; held aim was slipping out (was 0.02 from a 0 base; that was a flat ~120u tube)
float poleRadiusCap = 250.0       ; pole half-width CAP — 250 (=500u dia). MIDPOINT curve 2026-06-26: cap-400 grew
                                  ; too wide at long range, cap-150 was too narrow to catch 6000+ holds. The knee +
                                  ; half-slope below land between them; this cap (500u dia) only bites past ~11000u.
float poleKneeDist = 4500.0       ; MIDPOINT knee: full slope (0.03) up to 4500u (=150r/300dia — near/mid UNCHANGED),
                                  ; then HALF-slope (0.015) beyond → 6000=345dia, 8000=405dia: the average of the old
                                  ; too-narrow (capped 150) and the new too-wide (full slope). (user 2026-06-26)
; --- (2) swept wedge (only while swinging) ---
; NOTE: Papyrus Math.Acos returns DEGREES, so swingAngle is in degrees — these thresholds are degrees.
float aimDeadzoneDeg = 5.0        ; swept angle (deg) below this = not swinging, wedge off (pole still on)
float aimMaxWedgeDeg = 120.0      ; swept angle (deg) above this in one tick = frame-hitch, wedge discarded
float wedgeThickFloor = 45.0      ; wedge half-width floor (perpendicular to swing plane) — trimmed 10% 2026-06-04
float wedgeThickSlope = 0.072     ; wedge half-width growth per unit distance — trimmed 10% (was 0.08)
float wedgeThickCap = 720.0       ; wedge half-width cap (far range) — trimmed 10% (was 800)
; --- shared ---
float engineZoneDist = 1500.0     ; damage-tier boundary = engine/PLANCK melee-detection cap (~1500): inside it the engine also deals melee damage so the script's per-tick share is small; outside the script is the sole detector (full)
float knockbackRange = 10000.0    ; PushActorAway only within this dist (crash guard + no invisible far knockback)

; Cached forms — resolved once at Bankai activation, reused per scan
Spell cachedBleedSpell
MagicEffect cachedBleedMGEF
Spell cachedHitCooldownSpell
MagicEffect cachedHitCooldownMGEF
MagicEffect cachedSelfMGEF   ; this effect's own base record; lets the tick check the caster instead of an unbound self
Spell cachedBankaiStaggerSpell  ; cast on isStab tick — applies BankaiStaggerMGEF
Sound cachedBankaiOnSound      ; vanilla SFX (VOCShoutProjectilePush03) — kept as-is
Sound cachedBankaiOnVoice      ; custom voice line — plays simultaneously with OnSound
Sound cachedBankaiOnSFX2       ; custom SFX layer — plays simultaneously with OnSound
Sound cachedBankaiOffSound
Sound cachedBankaiHitSound
Sound cachedBankaiExtendSound  ; plays on beam extend — masks weapon-swap draw audio
Sound cachedBankaiRetractSound ; plays on beam retract — masks weapon-swap sheathe audio
Sound cachedBankaiLoopSound    ; sustained energy hum, looped while the extended blade is out
EffectShader cachedActivationEFSH  ; TurnUnFXShader — radiant burst during 4s activation pause
EffectShader cachedAuraEFSH        ; EnchBlueFXShader — sustained cyan aura on player during Bankai
Form cachedKoroseLight             ; MagicLightHealCircle01 (Skyrim.esm 0x10CDC8 — radius 512, golden, omni, persistent): a REAL light placed ON the Korose VICTIM so the screen-darken doesn't consume them (a shader sheen was too subtle to see). cast -> disintegration. (user 2026-06-20)
EffectShader cachedKoroseGlowEFSH  ; EnchShockFXShader (Skyrim.esm 0x59EDA) — CYAN shock SHIMMER on the Korose victim (the original "scion shimmer", restored + recolored from the gold EnchFireFXShader per user 2026-06-26). Enchant-shader path renders in VR (same family as the cyan aura EnchBlueFXShader). Played from cast, re-kicked at the kill, stopped at disintegration. If it reads purple rather than cyan, swap the FormID to a frost/blue shader. [[kb-vr-imod-not-rendering]]
ImageSpaceModifier cachedActivationIMOD  ; MAGBaneOfTheUndead — screen flash at activation moment
Explosion cachedKoroseCyanBurst          ; KILL-BEAT cyan cut — JCE030Cut3D_expl (JCE 0x87A, Force=0): JCE's own cyan dimensional-CUT art placed on the Korose victim (a clean energy slash, not a blast). A shock-burst clone (0x8B7, kept in ESP) was too big (user 2026-06-23). (user 2026-06-24)
Explosion cachedKoroseDeathSound         ; ShinsoKoroseDeathSound (0x8B9) — invisible sound-only explosion (clone of the Bane-of-Undead burst, MODL stripped, Force/Damage 0) carrying SNDR MAGRestorationBaneOfTheDeadExplosion2D. PlaceAtMe'd on the victim at the kill = the Bane explosion's SOUND, no visual/yeet. (user 2026-06-26)
ImageSpaceModifier cachedKoroseDarkenImod ; FadeToBlackHoldImod (Skyrim.esm 0xF756E) — HELD screen-darken for the Korose finisher. A HOLD imod renders in VR; the brief one-shot MAGBaneOfTheUndead via Apply() does NOT ([[kb-vr-imod-not-rendering]]). Senkei-style darkening, applied partial via Apply(strength).
Activator cachedKoroseDome          ; ShinsoKoroseDarkDome (ShinsoPersonal 0x8BC) — dark occluder sphere (mesh shinso\ShinsoDarkDome.nif, no collision) placed around the player for the Korose "domain": darkens the distant world via occlusion while the foreground (victim) stays lit by world lighting — REPLACES the screen-IMOD which washed the victim out. (user 2026-06-28)
Spell cachedKoroseWeather           ; JCEWeatherTrigger (JCE 0x8AC) — TESTED 2026-07-05, REJECTED (grayscale look); kept for reference, no longer used
Weather cachedKoroseWthr            ; ShinsoKoroseWeather (0x8C3, Soul Cairn ambience clone) — OWN dark weather for the Korose domain: dome + weather + ~25% IMAD stack (user 2026-07-05)
Weather m_preKoroseWeather = None    ; the weather active BEFORE we forced ours — restored INSTANTLY at teardown so the scene doesn't linger mid-transition (user 2026-07-05: "immediately revert... rather than letting it slowly transition")
ObjectReference m_koroseDomeRef     ; live placed dome ref — module-level so DoCleanup can clear it if Bankai ends mid-Korose (a stuck black dome around the player would be game-breaking)
Explosion cachedGroundDust          ; ShinsoGroundDust (0x8C5) — WhiteDustExplosion.nif + blade-vs-earth SNDRs, Force/Dmg 0: dust+scrape puff where the extended blade drags the floor (feel pass #3)
ObjectReference m_groundMarker      ; persistent XMarker repositioned each ground-contact tick (reused, not re-placed, to avoid PlaceAtMe/Delete churn at 4/sec); cleared in DoCleanup
GlobalVariable cachedDustReachGlob  ; ShinsoDustReach (0x8C6) — live-tunable distance DOWN the blade axis to spawn dust (slide to match the visual impact point). `set ShinsoDustReach to N`.
GlobalVariable cachedDustScaleGlob  ; ShinsoDustScale (0x8C7) — live-tunable SetScale on the dust puff (shrink the explosion). `set ShinsoDustScale to 0.3` etc.
Spell cachedJCEPower                      ; JCE_castJCE_Spell — Judgement Cut End dimensional-slash flourish, fired once on Bankai activation (C7)
Explosion cachedJCEKnockExpl              ; ShinsoJCEKnockExpl (0x8B8) — KnockDown-Always force blast, fired player-side of each enemy to FLING them away. Engine knockback (works at range; PushActorAway only staggered far enemies — Havok LOD). (user 2026-06-25)
Form cachedJCEKnockMarker                 ; XMarker (Skyrim.esm 0x3B) — spawned + repositioned to fire the knock blast at the offset point
GlobalVariable cachedJCEKnockForceGlob    ; ShinsoJCEKnockForce (0x8BD) — in-game-tunable PushActorAway force for the JCE knockback sweep (default 25). `set ShinsoJCEKnockForce to N` in console to tune live, no recompile. (user 2026-06-28)
GlobalVariable cachedJCEKnockModeGlob     ; ShinsoJCEKnockMode (0x8C0) — in-game-SWITCHABLE knockback MECHANISM for JCEKnockbackSweep (0=none,1=PushActorAway+AddIgnoredActor,2=+RagdollCollisionIgnored,3=+SetSetting startDist 0,4=engine-knockdown explosion,5=exclude+explosion,6=push no-exclude,7=RagdollInstant+push no-exclude [AI-disable workaround]). `set ShinsoJCEKnockMode to N` flips it live, no recompile/reload. (methodology harness, user 2026-06-28)
Spell cachedKoroseSlowSpell               ; ShinsoKoroseSlowSpell (0x8B6 → FaF Self, effect = vanilla VoiceSlowTimeEffect 0x48ACD @ mag 0.5) — 50% slow-time for the Korose finisher (Drama Phase B). (user 2026-06-23)
Keyword m_actorTypeAnimal
Spell cachedParalyzeSpell                 ; ShinsoKoroseParalyzeAbility (ShinsoPersonal 0x8BB) — OUR OWN copy of MG08ParalysisAbility (Constant-Effect Self, Paralysis archetype, Resist=None). AddSpell = instant + can't-miss. Owned per CLAUDE.md so other-mod overrides of the vanilla can't break it. (user 2026-06-27)
; --- Bankai-only techniques (T1 scaffolding; behaviour serviced in OnUpdate for T2/T3) ---
Spell cachedShikaiPower                   ; ShinsoShikaiPower (0x840) — removed on Bankai enter (Powers-menu declutter), re-added in DoCleanup
Spell cachedKorosePower                   ; ShinsoKorosePower (0x8A0) — LesserPower granted while Bankai active
Spell cachedButoPower                     ; ShinsoButoPower (0x8A2) — LesserPower granted while Bankai active
GlobalVariable cachedKoroseRequested      ; 0x8A4 — set to 1 by ShinsoPowerTrigger when Korose cast; serviced in OnUpdate (T2)
GlobalVariable cachedButoRequested        ; 0x8A5 — set to 1 by ShinsoPowerTrigger when Buto cast; serviced in OnUpdate (T3)
FormList cachedKoroseMarkList             ; 0x8A6 — actors the first-tick stab has speared this session (Korose candidate set)
Spell cachedButoProjSpell                 ; ShinsoBankaiProjSpell (0x86C) — fires the Buto projectile (0x8AC: full voice-push wave, slow/visible, ImpactForce 0); 6x from aim, visual-only (cone does the damage)
Sound cachedButoVoice                     ; ShinsoButoVoiceSOUN (0x8A9) — Buto voice STEP 2, plays ~2s in as the damage starts (FX\ShinsoPersonal\buto_voice.xwm)
Sound cachedKsnyVoice                      ; ShinsoKsnyVoiceSOUN (0x8AE) — Buto voice STEP 1, plays the instant Buto activates (FX\ShinsoPersonal\ksny_voice.xwm)
Sound cachedButoAmbientSlashSound
Form cachedButoAmbientMarker
Sound cachedButoRenjinSound                ; ShinsoButoRenjinSOUN (0x8B0) — overarching Buto SFX, plays at activation (FX\ShinsoPersonal\buto_renjin.xwm)
Sound cachedKoroseVoice                   ; ShinsoKoroseVoiceSOUN (0x8AB) — player-fillable spoken line for Korose (FX\Shinso\korose_voice.xwm; silent if absent)
Static cachedButoBladeStat                ; ShinsoShikaiBlade STAT (0x8B2 → shinsoshikaiblade.nif: white ~1500u thin, collision-free) — Buto cyclone fan blade
Activator cachedButoConeActi              ; ShinsoButoSpinnerSpike ACTI (0x8B3 → butoSpinnerSpike.nif: 8-streak engine-animated forward thrust-cone, SpecialIdle auto-loop) — Buto VFX

; === Session state (module-level so OnUpdate can access between firings) ===
; The MGEF that hosts this script has Duration=300 so the script stays bound for
; the full Bankai window. RegisterForSingleUpdate fires OnUpdate on the engine
; event queue; the script fully exits between ticks (no held stack frame).
bool bankaiRunning = false
bool m_nativePlanckGate = false     ; PluginInfo19: native session is the only gate writer
int m_bladeSession = 0              ; ShinsoNative v5 (plugin 10) native trigger+swap session; 0 = legacy poll swap
int m_bladeScanGeneration = 0 ; invalidates in-flight work, never a permanent cancel latch
bool m_bladeScanNative = false
bool m_bladeBloodNative = false
bool m_bladeNativeFailed = false    ; native fault this activation: legacy swap until the next Bankai
bool extendedEquipped = false
bool isEncumbered = false
bool firstScanAfterExtend = false   ; set on extend, consumed by next DoPiercingScan to grant 2x stab damage
bool butoRenjinActive = false       ; true during a Buto: Renjin burst — blocks blade extension for its duration (T3)
bool m_butoNative = false           ; ShinsoNative v4 drives the current barrage (ProcessButoPulse)
bool m_butoNativeOwned = false      ; native contact timers/block cues exist and still need ButoNativeEnd
bool m_butoOwed = false             ; ShinsoNative v4.2 (plugin version 7): owed-time damage, ProcessButoPulseOwed
bool m_butoTick = false             ; ShinsoNative v4.3 (plugin version 8): ONE frame-synced ProcessButoTick per pulse
int m_butoTickBloodCap = 6          ; v4.4 (plugin version 9) bleeds EVERY in-lane target incl. corpses: cap 32
Actor[] m_butoFlingQ        ; Buto kills waiting for the next pulse's corpse impulse (kill path C, 2026-10-20)
int m_butoFlingN = 0
bool m_butoNativeDeath = false      ; v4.3 split death: native deferred-kill/damage/ragdoll, Papyrus impulse only (A/B pending)
float m_butoFdx = 0.0               ; last barrage aim, for lethals drained at normal end
float m_butoFdy = 1.0
float m_butoLastDmg = 0.0
float lastSwingNoiseRT = 0.0        ; throttle for the per-SWING detection event (any swing is too big to miss — user 2026-07-04)
float bladeVisLen = 1500.0          ; visible extended-blade length (units) — ground-contact only fires if the blade reaches the floor within this. TUNABLE.
float lastGroundHitRT = 0.0         ; throttle for the terrain-contact dust/scrape/rumble (<=4/sec) so a drag makes a steady trail, not per-tick spam
; Buto cone geometry — shared by ButoConePulse (the actual hit) AND the bShinsoDebug cone outline,
; so the debug visual exactly matches the damage zone. THESE are the real tunables for Buto's reach/width.
float butoConeRange = 3500.0        ; forward LENGTH of the lane (units) — how far ahead it reaches. 3500 (user 2026-10-19)
float butoHalfWidth = 600.0         ; lateral half-width of the lane (units) — 600 => 1200 wide total (constant; cylinder, not cone)
float butoPitchClampDeg = 35.0      ; MAX lane pitch up/down (deg) — the lane TRACKS blade pitch (user 2026-07-07) but clamped for playability: covers steep slopes/stairs without allowing straight-up/down lanes. TUNABLE.
; Buto blood-shred: engine blood decals + a vanilla slash sound on every foe currently IN the cone (re-
; tested each pulse — a foe that walks or gets flung OUT of the cone stops getting hit). "Shredded by blades."
ImpactDataSet cachedBloodIPDS       ; BloodSprayImpactSetRed (Skyrim.esm 0x1F82A) — all-material→blood
Sound cachedBladeHitConfirm ; UI critical/sneak cue, cosmetic confirmation only
Sound cachedSlashSound              ; WPNImpactBladeVsFlesh (Skyrim.esm 0x137D4) — blade-vs-flesh impact (blood decal is silent)
VisualEffect cachedBloodSprayVFX    ; ShinsoButoBloodSprayRFCT (0x8B1 → BloodSprayDecap01 ARTO) — particle blood-spray overlay
int bloodNodeIdx = 0                 ; cycles body nodes so blood spreads across the target
float lastSwapTime = 0.0
float swapDebounce = 0.25
float elapsedSeconds = 0.0  ; tick-accumulated counter — pauses in menus/dialogue (engine halts OnUpdate)
float pollInterval = 0.15
float diagLastTime = 0.0  ; TEMP DIAG — last scan real-time, for tick-interval logging
int loopSoundInstance = -1  ; running instance ID of the extended-blade loop sound; -1 = not playing

; Previous-tick WEAPON blade axis — the swept-wedge spans prev->cur each tick so a
; fast swing's whole arc is covered (no inter-tick arc-over). Reset false on extend.
bool hasPrevPose = false
float prevDx = 0.0
float prevDy = 0.0
float prevDz = 0.0

; Cached weapon/perk references for the active session
Weapon m_bankaiBase      ; Kamishini no Yari base form (melee-only, no enchantment during Bankai)
Weapon m_bankaiExtended  ; Kamishini no Yari extended form (capsule + enchantment)
Weapon m_sealedWeapon    ; Shinso sealed form — returned on Bankai end
Perk m_staggerPerk


; Sequence resources are owned by this effect and reachable during interruption.
bool m_jceLaunchOwned = false
Actor m_sessionCaster
Actor m_koroseVictim
ObjectReference m_koroseLightRef
int m_butoAmbientGeneration = 0
int m_butoSlashNearID = -1
int m_butoSlashFarID = -1
ObjectReference m_butoSlashNearRef
ObjectReference m_butoSlashFarRef
ObjectReference m_butoConeRef
bool m_playerRooted = false
bool m_restoreMovementControl = false
bool m_restoreActivateControl = false
bool m_butoBladeHidden = false
bool m_koroseSlowOwned = false
bool m_koroseWeatherOwned = false
bool m_koroseImodOwned = false
bool m_koroseParalysisOwned = false
bool m_koroseVictimRooted = false
bool m_koroseDissolvePending = false
Actor[] m_jceHeldActors
int m_jceHeldCount = 0
bool m_jceExcludeOwned = false
bool m_planckGateOwned = false
float m_savedSwingThreshold ; legacy serialized fields, no longer restoration inputs
float m_savedStabThreshold
float m_savedHandThreshold
float[] m_planckBaseline
bool m_effectFinished = false
bool m_defeatRequested = false
bool m_activationAcquiring = false
; Player view angles track emulated HMD yaw/pitch; final real-headset check remains.
bool Property bShinsoHeadsetTargeting = true Auto

bool Function ContinueBankai(Actor Caster)
    if !bankaiRunning
        return false
    endif
    if m_effectFinished || m_defeatRequested || Caster == None
        DoCleanup(Caster, m_effectFinished)
        return false
    endif
    if Caster.IsDead() || Caster.IsBleedingOut() || Caster.GetActorValue("Health") <= 0.0 || ShinsoBankaiActive.GetValue() == 0.0
        DoCleanup(Caster, m_effectFinished)
        return false
    endif
    return true
EndFunction

Function ReleasePlayerRoot(Actor Caster)
    if m_playerRooted && Caster != None
        m_playerRooted = false
        Caster.SetDontMove(false)
    endif
    bool moveControl = m_restoreMovementControl
    bool activateControl = m_restoreActivateControl
    m_restoreMovementControl = false
    m_restoreActivateControl = false
    if moveControl || activateControl
        Game.EnablePlayerControls(moveControl, false, false, false, false, false, activateControl, false, 0)
    endif
EndFunction

Function ReleaseJCEActors()
    ; [SHINSO-BEAT] cancel/cleanup: release any still-registered crowd WITHOUT a push, and drop exclusions.
    if SKSE.GetPluginVersion("ShinsoNative") >= 1
        if ShinsoNative.GetVersion() >= 3
            ShinsoNative.ReleaseRegistered(Game.GetPlayer(), 0.0, false)
            ShinsoNative.IgnoreRegistered(false)
        endif
    endif
    int i = 0
    while i < m_jceHeldCount
        Actor a = m_jceHeldActors[i]
        m_jceHeldActors[i] = None
        if a != None
            if !a.IsDead()
                a.SetDontMove(false)
            endif
            if m_jceExcludeOwned
                PLANCK.RemoveIgnoredActor(a)
            endif
        endif
        i += 1
    endwhile
    m_jceHeldCount = 0
    m_jceExcludeOwned = false
EndFunction

Function ReleaseSequenceResources(Actor Caster)
    ReleasePlayerRoot(Caster)
    StopButoAmbientSlash()
    ReleaseJCEActors()
    if m_butoBladeHidden && Caster != None
        m_butoBladeHidden = false
        NetImmerse.SetNodeScale(Caster, "ShinsoBlade", 1.0, false)
        NetImmerse.SetNodeScale(Caster, "ShinsoBladeX", 0.0001, false)
    endif
    if m_butoConeRef != None
        ObjectReference cone = m_butoConeRef
        m_butoConeRef = None
        cone.Disable()
        cone.Delete()
    endif
    if m_koroseLightRef != None
        ObjectReference lightRef = m_koroseLightRef
        m_koroseLightRef = None
        lightRef.Disable()
        lightRef.Delete()
    endif
    if m_koroseVictim != None
        Actor victim = m_koroseVictim
        m_koroseVictim = None
        if m_koroseVictimRooted
            m_koroseVictimRooted = false
            victim.SetDontMove(false)
        endif
        if m_koroseParalysisOwned && cachedParalyzeSpell != None
            victim.RemoveSpell(cachedParalyzeSpell)
        endif
        if m_koroseDissolvePending
            m_koroseDissolvePending = false
            if victim.IsDead() && victim.Is3DLoaded()
                victim.AttachAshPile(Game.GetFormFromFile(0x0000001B, "Skyrim.esm"))
            else
                victim.SetAlpha(1.0, false)
            endif
            victim.SetCriticalStage(victim.CritStage_DisintegrateEnd)
        endif
        m_koroseParalysisOwned = false
        if cachedAuraEFSH != None
            cachedAuraEFSH.Stop(victim)
        endif
        if cachedKoroseGlowEFSH != None
            cachedKoroseGlowEFSH.Stop(victim)
        endif
    endif
    if m_koroseSlowOwned && Caster != None && cachedKoroseSlowSpell != None
        m_koroseSlowOwned = false
        Caster.DispelSpell(cachedKoroseSlowSpell)
    endif
EndFunction

; Reject nonfinite/invalid inputs with strict comparisons; never pass endpoints
; or rounding overshoot into the native. Endpoint band is <0.82 degrees.
float Function SafeAcos(float cosine, float invalidAngle)
    if !(cosine > -1.001 && cosine < 1.001)
        return invalidAngle
    endif
    if cosine > 0.9999
        return 0.0
    elseif cosine < -0.9999
        return 180.0
    elseif cosine > -0.9999 && cosine < 0.9999
        return Math.Acos(cosine)
    endif
    ; Exact inner boundaries remain valid even if strict comparisons reject them.
    ; These constants are comfortably inside the native's permitted interval.
    if cosine >= 0.0
        return Math.Acos(0.9999)
    endif
    return Math.Acos(-0.9999)
EndFunction

Actor Function SelectKoroseVictim(Actor Caster, float reach)
    Actor nearest = None
    Actor centered = None
    float nearestDist = reach + 1.0
    float centeredAngle = 181.0
    float centeredDist = reach + 1.0
    bool aimValid = false
    if bShinsoHeadsetTargeting && Caster.Is3DLoaded()
        aimValid = true
    endif
    float dx = 0.0
    float dy = 0.0
    float dz = 0.0
    if aimValid
        float pitch = Caster.GetAngleX()
        float yaw = Caster.GetAngleZ()
        float anglesFinite = (pitch - pitch) + (yaw - yaw)
        if anglesFinite > -1.0 && anglesFinite < 1.0 && pitch >= -90.0 && pitch <= 90.0 && yaw >= 0.0 && yaw <= 360.0
            float horizontal = Math.Cos(pitch)
            dx = Math.Sin(yaw) * horizontal
            dy = Math.Cos(yaw) * horizontal
            dz = -Math.Sin(pitch)
        else
            aimValid = false
        endif
    endif
    float ox = 0.0
    float oy = 0.0
    float oz = 0.0
    if aimValid
        ox = VRIK.VrikGetHmdX()
        oy = VRIK.VrikGetHmdY()
        oz = VRIK.VrikGetHmdZ()
        if ox == 0.0 && oy == 0.0 && oz == 0.0
            aimValid = false
        endif
    endif
    float poseFinite = (dx - dx) + (dy - dy) + (dz - dz) + (ox - ox) + (oy - oy) + (oz - oz)
    if !(poseFinite > -1.0 && poseFinite < 1.0)
        aimValid = false
    endif
    int i = cachedKoroseMarkList.GetSize()
    while i > 0
        i -= 1
        Actor a = cachedKoroseMarkList.GetAt(i) as Actor
        if a != None && !a.IsDead() && a.Is3DLoaded()
            float dist = Caster.GetDistance(a)
            if dist <= reach
                if dist < nearestDist
                    nearestDist = dist
                    nearest = a
                endif
                if aimValid
                    float vx = a.GetPositionX() - ox
                    float vy = a.GetPositionY() - oy
                    float vz = a.GetPositionZ() + a.GetHeight() * 0.5 - oz
                    float vlen = Math.Sqrt(vx * vx + vy * vy + vz * vz)
                    if vlen > 0.0001
                        float cosine = (vx * dx + vy * dy + vz * dz) / vlen
                        if cosine > 1.0
                            cosine = 1.0
                        endif
                        if cosine > 0.0 && cosine <= 1.0
                            float angle = SafeAcos(cosine, 181.0)
                            if angle < centeredAngle || (angle == centeredAngle && dist < centeredDist)
                                centered = a
                                centeredAngle = angle
                                centeredDist = dist
                            endif
                        endif
                    endif
                endif
            endif
        endif
    endwhile
    if centered != None
        return centered
    endif
    return nearest
EndFunction

Event OnEffectStart(Actor Target, Actor Caster)
    int bladePluginVersion = SKSE.GetPluginVersion("ShinsoNative")
    m_bladeScanNative = bladePluginVersion >= 17
    m_bladeBloodNative = bladePluginVersion >= 6
    cachedSelfMGEF = GetBaseObject()
    if Caster == None || Caster.IsDead() || Caster.IsBleedingOut() || Caster.GetActorValue("Health") <= 0.0
        self.Dispel()
        return
    endif
    if ShinsoBankaiActive.GetValue() != 0
        ; Toggle off — the running session's next OnUpdate detects this and runs cleanup.
        ; Dispel this fresh instance so its 300s timer doesn't sit idle.
        ShinsoBankaiActive.SetValue(0)
        DTrace("[SHINSO] Bankai toggled OFF by user")
        Debug.Notification("BANKAI OFF")
        self.Dispel()
        return
    endif

    ; === Variant detection (public) — resolve which public ESP is loaded so every own-plugin
    ; GetFormFromFile below targets it. Ship = ShinsoJCE.esp; probe 0x860. (Personal hardcodes the
    ; dev "ShinsoPersonal.esp".) Module-level pluginName so OnUpdate/DoCleanup reuse it this session.
    pluginName = "ShinsoJCE.esp"

    ; Once-per-day cooldown gate. Tracked via game-time days so sleeping refreshes
    ; the power, mirroring vanilla greater-power semantics. We can't use SPEL Type=Power
    ; because the engine cooldown blocks the re-cast that toggles Bankai off.
    GlobalVariable cooldownEnd = Game.GetFormFromFile(0x00088C, pluginName) as GlobalVariable
    float currentGameTime = Utility.GetCurrentGameTime()
    if cooldownEnd != None && currentGameTime < cooldownEnd.GetValue()
        float hoursLeft = (cooldownEnd.GetValue() - currentGameTime) * 24.0
        int hoursInt = hoursLeft as int
        if hoursInt < 1
            hoursInt = 1
        endif
        Debug.Notification("Bankai recharging — " + hoursInt + "h remaining")
        self.Dispel()
        return
    endif

    ; Refuse if Shikai is active
    if ShinsoLock.GetValue() != 0
        Debug.Notification("Cannot use during Shikai!")
        self.Dispel()
        return
    endif

    m_actorTypeAnimal = Game.GetForm(0x00013798) as Keyword

    ; Resolve forms
    m_sealedWeapon         = Game.GetFormFromFile(0x000860, pluginName) as Weapon
    Weapon extendedWeapon  = Game.GetFormFromFile(0x000861, pluginName) as Weapon
    m_bankaiBase          = Game.GetFormFromFile(0x00086F, pluginName) as Weapon
    m_bankaiExtended  = Game.GetFormFromFile(0x000862, pluginName) as Weapon
    Weapon equipped = Caster.GetEquippedWeapon(false)
    if equipped != m_sealedWeapon && equipped != extendedWeapon
        Debug.Notification("Shinso must be equipped!")
        self.Dispel()
        return
    endif

    ; Acquire the stable disk baseline before any Bankai side effects.
    m_nativePlanckGate = false
    m_planckBaseline = ShinsoPlanckSettings.ReadBaseline() ; once per Bankai activation
    if !ShinsoPlanckSettings.ValidBaseline(m_planckBaseline)
        Debug.Notification("Shinso: unable to read PLANCK configuration")
        self.Dispel()
        return
    endif
    m_activationAcquiring = true
    m_sessionCaster = Caster
    ShinsoBankaiActive.SetValue(1)
    if cooldownEnd != None
        cooldownEnd.SetValue(currentGameTime + 1.0)
        DTrace("[SHINSO] Cooldown set: next available at game-day " + (currentGameTime + 1.0))
    endif
    DTrace("[SHINSO] === BANKAI START === 300 sec window")
    ; Debug.Notification("BANKAI ON (5 min). Activate again to cancel.")   ; REMOVED 2026-06-26 (user)

    ; Stagger immunity — native perk (ModIncomingStagger × 0)
    m_staggerPerk = Game.GetFormFromFile(0x000872, pluginName) as Perk
    if m_staggerPerk != None
        Caster.AddPerk(m_staggerPerk)
        DTrace("[SHINSO] Stagger resist perk applied")
    endif

    ; === BANKAI STAT BUFFS ===
    Caster.ModAV("Health",  100.0)
    Caster.ModAV("Magicka", 100.0)
    Caster.ModAV("Stamina", 100.0)
    Caster.ModAV("MagickaRate", 20.0)
    Caster.ModAV("StaminaRate", 20.0)
    DTrace("[SHINSO] Stat buffs applied (+100 H/M/S, +20 M/S regen)")

    ; Halt the player BEFORE the blade swap so the activation cinematic
    ; begins cleanly. Player can still look around / fight; movement+activate disabled.
    m_restoreMovementControl = Game.IsMovementControlsEnabled()
    m_restoreActivateControl = Game.IsActivateControlsEnabled()
    Game.DisablePlayerControls(true, false, false, false, false, false, true, false, 0)
    ; Firmly ROOT the player in place for the flourish. DisablePlayerControls only disables locomotion
    ; INPUT; SetDontMove pins position — the proper player-freeze tool (replaces the incidental EnableAI(false)
    ; that used to half-pin the player). Keeps VRIK weapon aim + look free (kb-immobilize-player-aggro-vrik).
    ; Cleared at the matching SetDontMove(false) after the hold (+ OnEffectFinish/DoCleanup backups). (2026-06-29)
    m_playerRooted = true
    Caster.SetDontMove(true)

    ; Swap to Bankai blade — remove Shinso from inventory so it doesn't clutter during Bankai
    Caster.UnequipItem(equipped as Form, false, true)
    Caster.RemoveItem(equipped as Form, 1, true, None)
    Caster.AddItem(m_bankaiBase, 1, true)
    Caster.AddItem(m_bankaiExtended, 1, true)
    Caster.EquipItem(m_bankaiBase, false, true)

    ; Strip enchantment on base form so melee swings don't auto-fire beam
    m_bankaiBase.SetEnchantment(None)
    DTrace("[SHINSO] Enchantment stripped on base form (melee-safe state)")

    ; Cache forms once per Bankai activation (avoid GetFormFromFile in tight loop)
    cachedBleedSpell = Game.GetFormFromFile(0x000871, pluginName) as Spell
    cachedBleedMGEF  = Game.GetFormFromFile(0x0C367A, "Skyrim.esm") as MagicEffect
    cachedHitCooldownSpell = Game.GetFormFromFile(0x000879, pluginName) as Spell
    cachedHitCooldownMGEF  = Game.GetFormFromFile(0x000878, pluginName) as MagicEffect
    cachedBankaiStaggerSpell = Game.GetFormFromFile(0x00088F, pluginName) as Spell
    ; SOUN (not SNDR) FormIDs — Papyrus Sound type only accepts SOUN records
    cachedBankaiOnSound      = Game.GetFormFromFile(0x0193CD,   "Skyrim.esm") as Sound  ; VOCShoutProjectilePush03 (vanilla SFX, kept)
    cachedBankaiOnVoice      = Game.GetFormFromFile(0x00087B,   pluginName) as Sound  ; ShinsoBankaiOnVoiceSOUN
    cachedBankaiOnSFX2       = Game.GetFormFromFile(0x00087D,   pluginName) as Sound  ; ShinsoBankaiOnSFX2SOUN
    cachedBankaiOffSound     = Game.GetFormFromFile(0x00087F,   pluginName) as Sound  ; ShinsoBankaiOffSOUN
    cachedBankaiHitSound     = Game.GetFormFromFile(0x000881,   pluginName) as Sound  ; ShinsoBankaiHitSOUN
    ; Extend/retract: personal mod uses Bleach .xwm at FX\ShinsoPersonal\* via
    ; custom SOUN/SNDR records. No vanilla fallback — personal mode is Bleach-first.
    cachedBankaiExtendSound  = Game.GetFormFromFile(0x000883, pluginName) as Sound  ; ShinsoPersonalBankaiExtendSOUN
    cachedBankaiRetractSound = Game.GetFormFromFile(0x000885, pluginName) as Sound  ; ShinsoPersonalBankaiRetractSOUN
    cachedBankaiLoopSound    = Game.GetFormFromFile(0x0008C4, pluginName) as Sound   ; ShinsoBladeHumSOUN — OWN positional+looping hum (SNDR 0x8C0, FX\Shinso\blade_hum.xwm). Replaces the non-positional vanilla 0x5A6F7 that spammed "Unable to set position". Drop-in slot for a custom reiatsu hum. (feel pass #1)
    cachedActivationEFSH = Game.GetFormFromFile(0x0004C6D8, "Skyrim.esm") as EffectShader  ; TurnUnFXShader
    cachedKoroseLight    = Game.GetFormFromFile(0x0008B5, pluginName)  ; ShinsoKoroseOmniLight — custom OMNI gold light. Vanilla warm lights are SPOTS that point the wrong way when placed on an actor; an OMNI lights the body from all sides. Light Limit Fix (installed) renders it under the darken. (user 2026-06-22b)
    cachedKoroseGlowEFSH = Game.GetFormFromFile(0x00059EDA, "Skyrim.esm") as EffectShader  ; EnchShockFXShader — CYAN shock SHIMMER on the Korose victim (the original "scion shimmer"; restored + recolored from gold, user 2026-06-26)
    cachedAuraEFSH       = Game.GetFormFromFile(0x0005D608, "Skyrim.esm") as EffectShader  ; EnchBlueFXShader
    cachedBloodIPDS      = Game.GetFormFromFile(0x0001F82A, "Skyrim.esm") as ImpactDataSet ; BloodSprayImpactSetRed (Buto blood-shred)
    cachedBladeHitConfirm = Game.GetFormFromFile(0x000925, "ShinsoJCE.esp") as Sound
    cachedSlashSound     = Game.GetFormFromFile(0x000137D4, "Skyrim.esm") as Sound         ; WPNImpactBladeVsFlesh (Buto per-hit slash sound)
    cachedBloodSprayVFX  = Game.GetFormFromFile(0x0008B1, pluginName) as VisualEffect ; ShinsoButoBloodSprayRFCT (Buto blood-spray overlay)
    cachedActivationIMOD = Game.GetFormFromFile(0x0004780A, "Skyrim.esm") as ImageSpaceModifier  ; MAGBaneOfTheUndead
    cachedKoroseCyanBurst = Game.GetFormFromFile(0x00087A, "Judgement Cut End - ap05's Remake.esp") as Explosion  ; JCE030Cut3D_expl — cyan energy cut (Force=0); JCE is a hard master of the Personal variant
    cachedKoroseDeathSound = Game.GetFormFromFile(0x0008B9, pluginName) as Explosion  ; Bane explosion SOUND (invisible, sound-only)
    cachedKoroseDarkenImod = Game.GetFormFromFile(0x0008B4, pluginName) as ImageSpaceModifier  ; ShinsoKoroseDarkenImod — custom partial-black HOLD imod (alpha 190 ≈ 0.745 dusk), driven via ApplyCrossFade/RemoveCrossFade for a real fade IN and OUT (the old FadeToBlackHoldImod Apply-ramp latched and couldn't fade out). [[kb-vr-imod-not-rendering]]
    cachedKoroseDome      = Game.GetFormFromFile(0x0008C2, pluginName) as Activator  ; ShinsoKoroseJCEDome — JCE-style translucent dark dome (kept as FALLBACK; placement disabled 2026-07-05 in favor of JCE's weather)
    cachedKoroseWthr      = Game.GetFormFromFile(0x0008C3, pluginName) as Weather  ; ShinsoKoroseWeather — own dark (non-grayscale) domain weather (user 2026-07-05)
    cachedJCEPower = Game.GetFormFromFile(0x0008D0, "Judgement Cut End - ap05's Remake.esp") as Spell  ; JCE_castJCE_Spell — C7
    cachedJCEKnockExpl = None  ; retired public development control; use the baked shipping behavior
    cachedGroundDust     = Game.GetFormFromFile(0x0008C5, pluginName) as Explosion  ; ShinsoGroundDust — terrain-drag dust+scrape (feel pass #3)
    cachedDustReachGlob  = Game.GetFormFromFile(0x0008C6, pluginName) as GlobalVariable  ; ShinsoDustReach (live)
    cachedDustScaleGlob  = Game.GetFormFromFile(0x0008C7, pluginName) as GlobalVariable  ; ShinsoDustScale (live)
    cachedJCEKnockForceGlob = None  ; retired public development control; use the baked shipping behavior
    cachedJCEKnockModeGlob = None  ; retired public development control; use the baked shipping behavior
    cachedJCEKnockMarker = Game.GetFormFromFile(0x0000003B, "Skyrim.esm")                     ; XMarker (offset placement)
    ; Bankai-only techniques (T1) — own-plugin records (Personal variant)
    cachedShikaiPower      = Game.GetFormFromFile(0x000840, pluginName) as Spell
    cachedKorosePower      = Game.GetFormFromFile(0x0008A0, pluginName) as Spell
    cachedKoroseSlowSpell  = Game.GetFormFromFile(0x0008B6, pluginName) as Spell  ; Phase B 50% slow-time
    cachedParalyzeSpell    = Game.GetFormFromFile(0x0008BB, pluginName) as Spell   ; ShinsoKoroseParalyzeAbility — OUR OWN copy (owned per CLAUDE.md); AddSpell = instant can't-miss paralysis
    cachedButoPower        = Game.GetFormFromFile(0x0008A2, pluginName) as Spell
    cachedKoroseRequested  = Game.GetFormFromFile(0x0008A4, pluginName) as GlobalVariable
    cachedButoRequested    = Game.GetFormFromFile(0x0008A5, pluginName) as GlobalVariable
    cachedKoroseMarkList   = Game.GetFormFromFile(0x0008A6, pluginName) as FormList
    cachedButoProjSpell    = Game.GetFormFromFile(0x00086C, pluginName) as Spell  ; Buto projectile (fires 0x8AC), visual-only
    cachedButoBladeStat    = Game.GetFormFromFile(0x0008B2, pluginName) as Static  ; Buto cyclone fan blade
    cachedButoConeActi     = Game.GetFormFromFile(0x0008B3, pluginName) as Activator  ; Buto engine-animated streak-cone VFX
    cachedButoVoice        = Game.GetFormFromFile(0x0008A9, pluginName) as Sound   ; Buto voice step 2 (FX\ShinsoPersonal\buto_voice.xwm)
    cachedKsnyVoice        = Game.GetFormFromFile(0x0008AE, pluginName) as Sound   ; Buto voice step 1 / KSNY (FX\ShinsoPersonal\ksny_voice.xwm)
    cachedButoAmbientSlashSound = None ; ambient spatial slashes retired
    cachedButoAmbientMarker = None ; keep saved fields for cleanup only
    cachedButoRenjinSound  = Game.GetFormFromFile(0x0008B0, pluginName) as Sound   ; overarching Buto renjin SFX (FX\ShinsoPersonal\buto_renjin.xwm)
    cachedKoroseVoice      = Game.GetFormFromFile(0x0008AB, pluginName) as Sound   ; player-fillable Korose voice (silent if file absent)
    DTrace("[SHINSO] Sound cache: ON=" + (cachedBankaiOnSound != None) + " VOICE=" + (cachedBankaiOnVoice != None) + " SFX2=" + (cachedBankaiOnSFX2 != None) + " OFF=" + (cachedBankaiOffSound != None) + " HIT=" + (cachedBankaiHitSound != None) + " EXT=" + (cachedBankaiExtendSound != None) + " RET=" + (cachedBankaiRetractSound != None))

    ; Initialize session state for this run
    extendedEquipped = false
    isEncumbered = false
    lastSwapTime = 0.0
    elapsedSeconds = 0.0
    bankaiRunning = true
    butoRenjinActive = false
    m_bladeSession = 0
    m_bladeNativeFailed = false

    ; Grant the Bankai-only techniques and declutter the Powers menu by removing
    ; Shikai for the duration (restored in DoCleanup; quest watcher restores it if
    ; an orphaned Bankai ever skips cleanup). Clear any stale request flags + marks.
    if cachedKoroseRequested != None
        cachedKoroseRequested.SetValue(0)
    endif
    if cachedButoRequested != None
        cachedButoRequested.SetValue(0)
    endif
    if cachedKoroseMarkList != None
        cachedKoroseMarkList.Revert()
    endif
    ; Level-gated Bankai sub-powers (2026-07-02): Buto Renjin @40, Korose @50. Only grant the castable
    ; SPELL when the player qualifies, so under-level players get Bankai (@30) without its advanced
    ; techniques. The quest script announces these unlocks; here we gate the actual grant.
    int _lvl = Caster.GetLevel()
    if cachedKorosePower != None && _lvl >= 50
        Caster.AddSpell(cachedKorosePower, false)
    endif
    if cachedButoPower != None && _lvl >= 40
        Caster.AddSpell(cachedButoPower, false)
    endif
    if cachedShikaiPower != None && Caster.HasSpell(cachedShikaiPower)
        Caster.RemoveSpell(cachedShikaiPower)
    endif

    ; Activation soundscape — our custom Bankai sounds now play in ALL variants (un-gated 2026-06-08).
    ; The clashing JCE activation layers were muted in the launcher, so these no longer double up.
    if cachedBankaiOnSound != None
        cachedBankaiOnSound.Play(Caster)
    endif
    if cachedBankaiOnVoice != None
        cachedBankaiOnVoice.Play(Caster)
    endif
    if cachedBankaiOnSFX2 != None
        cachedBankaiOnSFX2.Play(Caster)
    endif

    ; Activation flash — must fire BEFORE the persistent aura so the aura doesn't
    ; immediately overlay/replace the flash visual within the same frame.
    if cachedActivationEFSH != None
        cachedActivationEFSH.Play(Caster, 4.0)
    endif
    if cachedActivationIMOD != None
        cachedActivationIMOD.Apply()
    endif

    ; World-space golden burst — explosion geometry renders in VR where the
    ; EFSH/IMOD above (screen-space) do not.
    ; REMOVED 2026-06-14 (user): ExplosionTurnUndeadMass01's vanilla burst sound was the
    ; "doubled vanilla power activation sound." JCE's flourish already covers the activation
    ; visual in the Personal/JCE variants, so dropping the golden burst loses nothing here.
    ; (When mirroring to the shared script, gate this on `cachedJCEPower == None` so the
    ;  no-JCE Shinso.esp keeps it as its sole activation flash.)
    ; if cachedActivationExplosion != None
    ;     Caster.PlaceAtMe(cachedActivationExplosion)
    ; endif

    m_activationAcquiring = false
    if !ContinueBankai(Caster)
        return
    endif
    SetPlanckGate(false)
    if !ContinueBankai(Caster)
        return
    endif

    ; === C7 — Judgement Cut End dimensional-slash flourish on Bankai activation ===
    ; Fired once, here only (never on deactivation; cooldown already cleared above).
    ; JCE_castJCE_Spell runs its own self-contained FX-launcher sequence in parallel.
    if cachedJCEPower != None
        m_jceLaunchOwned = true
        cachedJCEPower.Cast(Caster, Caster)
        DTrace("[SHINSO] JCE flourish cast on activation")
    else
        DTrace("[SHINSO] JCE power not present (no-JCE variant or master absent)")
    endif

    ; Hold the freeze: cover the full JCE flourish (~6.64s) when JCE is present; a short
    ; pause otherwise (the no-JCE variant has no cinematic to cover, so don't over-hold).
    ; The sword stays drawn the whole time now — JCE no longer holsters it (see zzz_ap05sFXsc).
    if cachedJCEPower != None
        ; Nominal sync anchored to observing JCE invulnerability (user: knockback landed ~2-3s late AND control returned
        ; ~5s too late). JCE's flourish (zzz_ap05sFXsc branch 2) AddSpells its invulnerability ability (0x8AE) on the
        ; player at the sequence's t=0, and casts its own stagger (spStagger) at t~6.0 — i.e. WHEN the slashes connect.
        ; So: wait for that ability to APPEAR (= JCE actually started; absorbs any startup lag), then fire the
        ; knockback at the same t~6.0 hit/stagger beat so the fling reads as the cut throwing them. Both are measured
        ; from JCE's t=0 -> they stay in sync even if JCE's start is delayed. Then restore control IMMEDIATELY after
        ; the fling — JCE itself frees control at its t~6.7; the old ~5s post-hold was overriding that and re-locking
        ; the player long after the visuals ended. jceKnockAt TUNABLE (lower = fling lands earlier). (2026-06-29)
        float jceKnockAt = 5.5
        Spell jceInvuln = Game.GetFormFromFile(0x0008AE, "Judgement Cut End - ap05's Remake.esp") as Spell
        if jceInvuln != None
            float tPoll = 0.0
            while !Caster.HasSpell(jceInvuln) && tPoll < 2.5   ; wait until JCE has actually started
                Wait(0.1)
                if !ContinueBankai(Caster)
                    return
                endif
                tPoll += 0.1
            endwhile
        endif
        ; [SHINSO-BEAT 2026-10-18] With ShinsoNative v3 the knockback lives in JCE's freeze effect itself
        ; (zzz_ap05sFXsc_Timestop): registered at freeze start, released+pushed nearest-first in one call at
        ; freeze end. Here we only follow JCE's clock (measured from t0, so VM drift does not accumulate),
        ; then free the player, alarm the crowd in one call and keep the 1 s PLANCK tail. No v3: old sweep.
        bool beatNative = false
        if SKSE.GetPluginVersion("ShinsoNative") >= 1
            beatNative = ShinsoNative.GetVersion() >= 3
        endif
        if beatNative
            float jceT0 = Utility.GetCurrentRealTime()
            Caster.CreateDetectionEvent(Caster, 100)
            while Utility.GetCurrentRealTime() - jceT0 < 6.9
                Wait(0.1)
                if !ContinueBankai(Caster)
                    return
                endif
            endwhile
            ReleasePlayerRoot(Caster)
            int alarmed = 0
            if ShinsoNative.GetVersion() >= 4
                alarmed = ShinsoNative.ProcessAlarmRegistered(Caster)   ; Papyrus Tweaks-excluded name = frame-synced
            else
                alarmed = ShinsoNative.AlarmRegistered(Caster)
            endif
            Wait(1.0)
            int unignored = ShinsoNative.IgnoreRegistered(false)
            DTrace("[SHINSO-BEAT] bankai follow t=" + (Utility.GetCurrentRealTime() - jceT0) + " alarmed=" + alarmed + " unignored=" + unignored)
        else
            Wait(jceKnockAt)             ; JCE-start -> the hit/stagger beat (VM-scheduled; not a timing guarantee)
            if !ContinueBankai(Caster)
                return
            endif
            JCEKnockbackSweep(Caster)    ; method-driven knockback (ShinsoJCEKnockMode/Force) + assault registration
        endif
        if !ContinueBankai(Caster)
            return
        endif
    else
        Wait(4.0)
        if !ContinueBankai(Caster)
            return
        endif
    endif
    ; Restore the movement/activation controls this sequence disabled and release its root.
    ReleasePlayerRoot(Caster)

    ; Persistent aura starts AFTER the activation flash completes. Plays for the
    ; full Bankai window — stopped in DoCleanup.
    if cachedAuraEFSH != None
        cachedAuraEFSH.Play(Caster, 300.0)
    endif

    BladeNativeBegin(Caster)
    if bankaiRunning && !m_effectFinished && Caster != None && (cachedSelfMGEF == None || Caster.HasMagicEffect(cachedSelfMGEF))
        RegisterForSingleUpdate(pollInterval)
    endif
EndEvent

Event OnUpdate()
    if !bankaiRunning || m_effectFinished
        return
    endif

    Actor Caster = GetCasterActor()
    if Caster == None
        ; Caster ref lost (cell unload, dispel quirk). Don't silently bail — that
        ; can permanently leak the stagger perk if OnEffectFinish never fires.
        ; Fall back to the player and force cleanup.
        Caster = Game.GetPlayer()
        if Caster != None
            DoCleanup(Caster)
        else
            bankaiRunning = false
            UnregisterForUpdate()
        endif
        return
    endif

    if !ContinueBankai(Caster)
        return
    endif

    ; Session end conditions
    ; Accumulate elapsed time — naturally pauses when OnUpdate doesn't fire (menus, dialogue, pause)
    elapsedSeconds += pollInterval

    ; 5-min time limit RE-ENABLED 2026-06-30 (user). NOTE: the host effect Duration (ShinsoPersonalBankaiProtoPower,
    ; ShinsoPersonal.esp) is still overridden to 99999 from the 2026-06-20 test — restore it to 300 via xelib (needs a
    ; full restart to load) so the effect itself also expires; the script check below is the primary enforcer meanwhile.
    if ShinsoBankaiActive.GetValue() == 0 || elapsedSeconds >= 300.0
        DoCleanup(Caster)
        return
    endif

    ; --- T2: Korose (Kamishini no Yari) — finisher request ---
    ; Casting the Korose power set this flag (via ShinsoPowerTrigger). Finish the
    ; CLOSEST speared foe within reach, disintegrate it, then end Bankai immediately.
    if cachedKoroseRequested != None && cachedKoroseRequested.GetValue() >= 1.0
        cachedKoroseRequested.SetValue(0)
        if BladeHoldForTechnique()
            ; Gate-check: don't fire with the blade extended (capsule form held) — retract first.
            Debug.Notification("Retract the blade first")
        else
            ServiceKorose(Caster)
            if !bankaiRunning
                return   ; Korose ended Bankai — stop processing this tick
            endif
            BladeResumeAfterTechnique()
        endif
    endif

    ; --- T3: Buto: Renjin — immobilize then forward flurry ---
    if cachedButoRequested != None && cachedButoRequested.GetValue() >= 1.0
        cachedButoRequested.SetValue(0)
        if BladeHoldForTechnique()
            ; Gate-check: don't fire with the blade extended (capsule form held) — retract first.
            Debug.Notification("Retract the blade first")
        else
            ServiceButo(Caster)
            ; ServiceButo doesn't end Bankai today, so this guard is currently inert — kept
            ; to mirror the Korose path and stay correct if Buto ever gains an end-Bankai exit.
            if !bankaiRunning
                return
            endif
            BladeResumeAfterTechnique()
        endif
    endif

    if !ContinueBankai(Caster)
        return
    endif
    bool triggerHeld = VRIK.VrikIsTriggerPressed(false)

    ; Form swap: base form (melee-only) <-> extended form (capsule + enchantment)
    ; Debounced — bounds OnEquipped/OnUnequipped broadcast volume across the load order.
    ; (Mode A form-swap-free extend was tried 2026-06-26 and REVERTED — the form-swap is the only way to get the
    ;  long-blade HIGGS collision; see [[kb-shinso-weapon-forms-vr-display]] "THE COLLISION WALL".)
    float nowTime = GetCurrentRealTime()
    if m_bladeSession > 0
        BladeNativeCheck(Caster)   ; v5: the DLL saw the trigger and swapped; effects arrive via OnShinsoBladeSwap
    elseif triggerHeld && !extendedEquipped && (nowTime - lastSwapTime) >= swapDebounce && !butoRenjinActive
        ; NO UnequipItem (the REAL doubler 2026-06-27): UnequipItem sheathed the base = one sound, then EquipItem
        ; re-drew = a second = the "doubled equip sound". EquipItem ALONE auto-replaces the equipped weapon IN-HAND
        ; while drawn (no sheathe/re-draw) → only the custom extend SFX is heard. abSilent=true also kills the
        ; inventory equip click. (The old SendAnimationEvent "fix" was redundant + added yet another equip sound.)
        Caster.EquipItem(m_bankaiExtended as Form, false, true)
        BankaiExtendEffects(Caster, nowTime)
    elseif !triggerHeld && extendedEquipped && (nowTime - lastSwapTime) >= swapDebounce
        BankaiRetract(Caster, nowTime)
    endif

    ; Over-encumber while trigger held (beam extended), release when not
    if triggerHeld && !isEncumbered
        Caster.DamageAV("CarryWeight", 9999.0)
        isEncumbered = true
    elseif !triggerHeld && isEncumbered
        Caster.RestoreAV("CarryWeight", 9999.0)
        isEncumbered = false
    endif

    ; Pierce scan: only when extended form is actually equipped (gate by extendedEquipped,
    ; not by GetEquippedWeapon — avoids redundant call and naturally covers debounce window)
    if triggerHeld && extendedEquipped
        SetPlanckGate(true)   ; reassert before each extended hit window, independent of actor count
        if !ContinueBankai(Caster)
            return
        endif
        DoPiercingScan(Caster)
        ; release DURING the scan: retract now, not after the next 0.15 s poll (debounce kept)
        if m_bladeSession <= 0 && bankaiRunning && extendedEquipped && !VRIK.VrikIsTriggerPressed(false)
            float afterScan = GetCurrentRealTime()
            if (afterScan - lastSwapTime) >= swapDebounce
                BankaiRetract(Caster, afterScan)
            endif
        endif
    endif

    ; Re-arm for next tick
    if bankaiRunning && !m_effectFinished && Caster != None && (cachedSelfMGEF == None || Caster.HasMagicEffect(cachedSelfMGEF))
        RegisterForSingleUpdate(pollInterval)
    endif
EndEvent

Event OnEffectFinish(Actor Target, Actor Caster)
    m_effectFinished = true
    if m_activationAcquiring
        ; The opening owns its acquisition until its next explicit continuation check.
        return
    endif
    ; Safety net — if MGEF duration naturally expires (or external Dispel mid-session), ensure cleanup
    if bankaiRunning
        DTrace("[SHINSO] OnEffectFinish reached with session active; cleaning up")
        if Caster == None
            Caster = Game.GetPlayer()
        endif
        DoCleanup(Caster, true)   ; true = from OnEffectFinish → skip native self-calls (engine handles teardown)
    endif
EndEvent

; Actor events are also delivered to ActiveMagicEffects (stock SprigganFXSCRIPT uses bleedout).
Event OnEnterBleedout()
    RequestDefeatCleanup()
EndEvent

Event OnDying(Actor killer)
    RequestDefeatCleanup()
EndEvent

Event OnDeath(Actor killer)
    RequestDefeatCleanup()
EndEvent

Function RequestDefeatCleanup()
    m_defeatRequested = true
    if bankaiRunning
        ShinsoBankaiActive.SetValue(0.0)
        if !m_activationAcquiring
            DoCleanup(m_sessionCaster, m_effectFinished)
        endif
    endif
EndFunction

; T2: Korose finisher. Picks the CLOSEST marked (speared) actor within koroseRange,
; kills it, confirms death (essential/protected NPCs survive — no half-disintegrated
; state), then disintegrates the corpse to ash via the engine critical-stage path
; (same mechanism as the Destruction "Disintegrate" perk; precedents:
; bwcnightingaleghostscript / dagon_script_ondeathturnintoactivator). Ends Bankai.
Function ServiceKorose(Actor Caster)
    float koroseRange = 256.0   ; TUNABLE — "lunge" reach; Gin must close in to finish
    if cachedKoroseMarkList == None
        cachedKoroseMarkList = Game.GetFormFromFile(0x0008A6, pluginName) as FormList
    endif
    ; CAPTURE the victim at ACTIVATION — closest alive speared actor in reach. Locked NOW so the
    ; immobilize window can't let it escape: range is checked ONCE here, never again at fire time.
    Actor victim = None
    if cachedKoroseMarkList != None
        victim = SelectKoroseVictim(Caster, koroseRange)
    endif
    if victim == None
        Debug.Notification("Korose: no speared foe in reach")
        return   ; nothing to finish — no immobilize, Bankai continues
    endif

    m_koroseVictim = victim

    ; PHASE B — 50% SLOW-TIME for the whole dramatic finisher. Vanilla Slow Time MGEF, magnitude 0.5 (the
    ; magnitude IS the time-scale: 1=normal, 0.5=half). FaF/Self, cast here, DispelSpell'd after the dissolve.
    ; This is JCE's proven pattern (zzz_ap05sFXsc_Timestop). (user 2026-06-23)
    if cachedKoroseSlowSpell != None
        m_koroseSlowOwned = true
        cachedKoroseSlowSpell.Cast(Caster)
    endif

    ; STEP 1 voice (korose) + immobilize the player — same root as Buto (rooted; fighting LEFT ON so
    ; the blade stays visible). Locked for the whole ~3s windup + the disintegrate follow-through.
    if cachedKoroseVoice != None
        cachedKoroseVoice.Play(Caster)
    endif
    ; SetDontMove ALONE — immobilize WITHOUT DisablePlayerControls so NPCs keep ATTACKING the rooted player
    ; (DisablePlayerControls' movement-disable makes the player un-attackable). (user 2026-06-22b)
    m_playerRooted = true
    Caster.SetDontMove(true)

    ; LIGHT THE VICTIM from the start of the cast — a REAL light (not a shader sheen) placed on their body so
    ; the screen-darken (below) can't swallow them: everything else fades to dark, the marked figure stays lit.
    ; (An IMOD darkens the whole frame uniformly, so we can't EXEMPT them — we make them genuinely lit.) A
    ; placed LIGH renders in VR; the victim is rooted (SetDontMove) so the light stays on them. Removed at the
    ; disintegration. m_koroseLightRef is effect-scoped so interruption cleanup can reach it.
    m_koroseLightRef = None
    if victim != None && victim.Is3DLoaded() && cachedKoroseLight != None
        m_koroseLightRef = victim.PlaceAtMe(cachedKoroseLight)
    endif
    ; GOLD FIRE GLOW from the start — the real "they stay lit" mechanism. The placed LIGH above is a vanilla
    ; SPOT light that points the wrong way (no warm OMNI vanilla light exists), so it never lit the victim; an
    ; enchant-shader EFSH renders on an actor in VR (proven by the cyan aura). (user 2026-06-22)
    if victim != None && victim.Is3DLoaded() && cachedKoroseGlowEFSH != None
        cachedKoroseGlowEFSH.Play(victim, -1.0)
    endif

    ; DRAMA — darken the world for the finisher (Senkei-style, renders in VR). cachedKoroseDarkenImod is our
    ; custom partial-black HOLD imod (ShinsoKoroseDarkenImod, alpha 190 ≈ 0.745 dusk — NOT full black, so the
    ; lit victim + cyan dissolve + gold burst stay visible). Drive it with the engine-native crossfade pair:
    ; ApplyCrossFade fades IN to the imod's configured dusk, RemoveCrossFade (at the end) fades it OUT — a
    ; REAL fade BOTH ways. (The old stepped Apply ramp couldn't fade out: a latched HOLD imod ignores weaker
    ; re-Apply, so only .Remove() cleared it = the pop.) [[kb-vr-imod-not-rendering]]
    ; DOME replaces the screen-IMOD (user 2026-06-28): place a dark occluder sphere AROUND THE PLAYER. It darkens
    ; the distant world via occlusion but leaves the foreground (victim) lit by world lighting — so the victim no
    ; longer needs to fight a full-frame post-process. Scale 0.75 (user). Has a ~5s texture-stream "mesh" phase on
    ; spawn (accepted). BlockActivation so it can't be interacted with. Removed at the darken-OUT below + DoCleanup.
    ; KOROSE DOMAIN STACK (user 2026-07-05): our textured dome + OWN dark weather + ~25% IMAD.
    ; (JCE's own weather tested and REJECTED — grayscale desaturation.)
    if cachedKoroseWthr != None
        m_preKoroseWeather = Weather.GetCurrentWeather()   ; cache what was actually playing, for an instant revert later
        m_koroseWeatherOwned = true
        cachedKoroseWthr.ForceActive(true)   ; instant switch in; released at darken-OUT + DoCleanup
        ; [DESCAFFOLD 2026-07-06] Debug.Notification("[Shinso 07-05B] Korose: own weather + dome")   ; TEMP-DIAG build stamp
    endif
    if cachedKoroseDome != None
        m_koroseDomeRef = Caster.PlaceAtMe(cachedKoroseDome, 1, false, false)
        if m_koroseDomeRef != None
            m_koroseDomeRef.SetScale(0.75)
            m_koroseDomeRef.BlockActivation(true)
            ; [DESCAFFOLD 2026-07-06] Debug.Notification("[Shinso 07-05C] Korose dome PLACED")   ; TEMP-DIAG
        else
            ; [DESCAFFOLD 2026-07-06] Debug.Notification("[Shinso 07-05C] Korose dome PlaceAtMe returned None")   ; TEMP-DIAG
        endif
    else
        ; [DESCAFFOLD 2026-07-06] Debug.Notification("[Shinso 07-05C] Korose dome resolve is None (ACTI 0x8C2 not found)")   ; TEMP-DIAG
    endif
    ; LESSER screen-IMOD layer (user 2026-07-04): ~25% (IMAD 0x8B4 alpha retuned 190 -> 64 via xelib).
    if cachedKoroseDarkenImod != None
        m_koroseImodOwned = true
        cachedKoroseDarkenImod.ApplyCrossFade(0.5)   ; TUNABLE fade-in seconds
    endif

    ; ROOT + FREEZE the CAPTURED victim + wrap it in the cyan skin shader, held until the kill+disintegrate.
    ; EnableAI(false) STOPS IT ATTACKING the player during the finisher — SetRestrained does NOT (restrained
    ; actors "continue to think and fight"; verified 2026-06-23). This is JCE's freeze pattern; AI is re-enabled
    ; right BEFORE the Kill so the death is clean (no AI-disabled death-teleport). SetDontMove kept too. (user 2026-06-23)
    if victim != None && victim.Is3DLoaded()
        ; Root in place but leave it STANDING through the windup — the paralysis (ragdoll) is applied later, at the
        ; midpoint (cyan-burst beat), so the victim collapses at the dramatic moment instead of from the very start
        ; (user 2026-06-27). SetDontMove alone stops movement but the victim keeps standing.
        m_koroseVictimRooted = true
        victim.SetDontMove(true)
        if cachedAuraEFSH != None
            cachedAuraEFSH.Play(victim, -1.0)
        endif
    endif

    ; STEP 2 voice (ksny) — restore the ~1.3s gap from the korose voice. ApplyCrossFade above is NON-BLOCKING
    ; (it starts the fade and returns instantly; the fade runs async), so it no longer eats the ~0.8s the old
    ; stepped-Apply fade-in loop did → without this the two voices fired too close together (user 2026-06-22).
    ; Nominal real-time gap; VM load can delay resumption. TUNABLE korose->ksny gap.
    Utility.Wait(1.3)
    if !ContinueBankai(Caster)
        return
    endif
    if cachedKsnyVoice != None
        cachedKsnyVoice.Play(Caster)
    endif

    ; KILL-BEAT CYAN BURST — a Force-0 cyan energy burst (ShinsoKoroseCyanBurst) on the victim as its own beat
    ; before the kill. Replaced the blue Bane-of-Undead burst (inappropriate particles + Force=15 was yeeting
    ; NPCs). Force=0 / Damage=0 → pure visual: no knockback, no incidental AoE aggro. (user 2026-06-23)
    ; KILL-BEAT CYAN CUT — JCE's own cyan dimensional-cut art on the victim (a clean energy slash for the kill).
    ; Replaced the shock-burst clone (too big/electric, user 2026-06-23). Force=0 → pure visual. (user 2026-06-24)
    float cutBeatStart = Utility.GetCurrentRealTime()
    Utility.Wait(0.5)
    if !ContinueBankai(Caster)
        return
    endif
    ; PARALYSIS half a second BEFORE the cyan-cut beat (user 2026-06-27): the victim stood frozen (SetDontMove) through the windup; NOW — at
    ; the earlier collapse beat, before the cyan cut — it COLLAPSES (ragdoll) as if struck down, rather
    ; than ragdolling from the very start. Owned, condition-stripped ability = instant + can't-miss ([[kb-mgef-reuse-conditions]]).
    if victim != None && victim.Is3DLoaded() && cachedParalyzeSpell != None
        m_koroseParalysisOwned = !victim.HasSpell(cachedParalyzeSpell)
        victim.AddSpell(cachedParalyzeSpell, false)
    endif

    ; Keep the original cut beat instead of adding a fresh half-second after
    ; paralysis processing. A busy VM can still resume later than the deadline.
    float remainingToCut = cutBeatStart + 1.0 - Utility.GetCurrentRealTime()
    if remainingToCut > 0.0
        Utility.Wait(remainingToCut)
    endif
    if !ContinueBankai(Caster)
        return
    endif
    if victim != None && victim.Is3DLoaded() && cachedKoroseCyanBurst != None
        victim.PlaceAtMe(cachedKoroseCyanBurst)
    endif

    ; KILL-BEAT LIGHT SURGE — flare a BRIGHTER golden light on the victim (on top of the steady one) so they
    ; blaze as they die, even under the darken; re-punch the cyan aura too (no swap). (user 2026-06-21)
    if victim != None && victim.Is3DLoaded()
        if cachedKoroseGlowEFSH != None
            cachedKoroseGlowEFSH.Play(victim, -1.0)   ; re-kick the cyan shimmer for a surge at the kill
        endif
        if cachedAuraEFSH != None
            cachedAuraEFSH.Play(victim, -1.0)
        endif
    endif

    ; JUDGEMENT BEAT — hold ~1.5s with darken + light + aura all up: the dramatic pause before the end,
    ; where the surge light reads best (user 2026-06-21).
    Utility.Wait(1.5)
    if !ContinueBankai(Caster)
        return
    endif

    ; THEN the kill + disintegration, a beat AFTER the burst — so the dust follows the hit, not with it.
    Utility.Wait(0.7)
    if !ContinueBankai(Caster)
        return
    endif
    ; Kill the CAPTURED victim regardless of where it ran (Kill works at any distance). Disintegrate
    ; to ash if it actually died + is loaded (essential → bleedout, no ash; still counts as slain).
    if victim != None
        ; DEATH SOUND BEFORE the kill — the Bane-of-Undead explosion's SOUND (invisible explosion). Play it, hold a
        ; very short beat, THEN kill, so the sound is heard rather than cut off by the instant death (user 2026-06-26).
        if victim.Is3DLoaded() && cachedKoroseDeathSound != None
            victim.PlaceAtMe(cachedKoroseDeathSound)
        endif
        Utility.Wait(0.1)
        if !ContinueBankai(Caster)
            return
        endif
        ; PARALYSIS yeet-guard (2026-06-27): a SetDontMove'd actor that DIES launches its ragdoll
        ; ([[kb-setdontmove-death-ragdoll-launch]]). With the victim now paralyzed (ragdolled), un-root it BEFORE the
        ; Kill so the corpse dissolves in place instead of being flung; Paralysis keeps it down regardless. Then the
        ; disintegration (SetCriticalStage below) consumes the body → ash.
        m_koroseVictimRooted = false
        victim.SetDontMove(false)
        victim.SendAssaultAlarm()   ; the execution IS a crime — register the assault (bounty + witnesses report a murder) BEFORE the kill
        Caster.CreateDetectionEvent(Caster, 100)   ; the execution is unmissable — witnesses learn exactly where the killer stands (NO StartCombat for Korose; user 2026-07-04)
        victim.Kill(Caster)
        Utility.Wait(0.4)       ; x2 under the 0.5x slow-time (was 0.2)
        if !ContinueBankai(Caster)
            return
        endif
        if victim.IsDead() && victim.Is3DLoaded()
            ; (death sound moved ABOVE the Kill — 2026-06-26 — so it plays before death, not after)
            ; The victim's light ends HERE — the disintegration takes over the visual (user 2026-06-20).
            if m_koroseLightRef != None
                m_koroseLightRef.Disable()
                m_koroseLightRef.Delete()
                m_koroseLightRef = None
            endif
            m_koroseDissolvePending = true
            victim.SetCriticalStage(victim.CritStage_DisintegrateStart)
            ; DISSOLVE TRANSITION — SetCriticalStage alone pops straight to ash; the vanilla dissolve
            ; needs SetAlpha(0,fade) to fade the body out over ~1s (the cyan skin shader stays on through
            ; the fade → cyan dissolve). Pattern: bwcnightingaleghostscript + UESP EFSH docs.
            victim.SetAlpha(0.0, true)
            Utility.Wait(2.0)   ; x2 under the 0.5x slow-time (was 1.0): the dissolve runs on game-time
            if !ContinueBankai(Caster)
                return
            endif
            ; Leave a pile of ash (the shock-Disintegrate look) — DefaultAshPile1 (Skyrim.esm ACTI 0x1B).
            m_koroseDissolvePending = false
            victim.AttachAshPile(Game.GetFormFromFile(0x0000001B, "Skyrim.esm"))
            victim.SetCriticalStage(victim.CritStage_DisintegrateEnd)
            Utility.Wait(0.3)   ; ending sped up ~0.5s (user 2026-06-25) — trims the tail AFTER the ash forms
            if !ContinueBankai(Caster)
                return
            endif
        else
            if m_koroseParalysisOwned && cachedParalyzeSpell != None
                m_koroseParalysisOwned = false
                victim.RemoveSpell(cachedParalyzeSpell)   ; survived — lift the paralysis ability so it can move again
            endif
            victim.SetDontMove(false)   ; survived (essential/bleedout) — un-root.
            if m_koroseLightRef != None
                m_koroseLightRef.Disable()
                m_koroseLightRef.Delete()
                m_koroseLightRef = None   ; clear the light on the survive path too
            endif
        endif
        if cachedAuraEFSH != None
            cachedAuraEFSH.Stop(victim)   ; clear the skin shader (separate instance from the player aura)
        endif
        if cachedKoroseGlowEFSH != None
            cachedKoroseGlowEFSH.Stop(victim)   ; clear the cyan shimmer
        endif
    endif

    ; END the slow-time — windup + kill + dissolve are done; resume normal speed for the fade-out + release.
    ; DispelSpell ends a FaF Slow Time early (JCE's pattern, zzz_ap05sFXsc_Timestop:27). (user 2026-06-23)
    if cachedKoroseSlowSpell != None
        m_koroseSlowOwned = false
        Caster.DispelSpell(cachedKoroseSlowSpell)
    endif

    ; WORLD EASE-BACK + RELEASE (user 2026-07-07): the fade the user liked STAYS, but it must NOT lengthen
    ; the finisher or the hold ("I need there to be a duration without making the end spell any longer...
    ; certainly not the holding player in place part — that gets old"). So the player is RELEASED the instant
    ; the kill/dissolve finishes, and the dome + weather + IMOD fade plays out ASYNC while they're already
    ; free to move — an ambient ease-out, not a lock. Disable(true)/SetActive/RemoveCrossFade only START the
    ; engine fades; they render on their own, so nothing here holds the player. (Net: LESS held time than
    ; before, not more — the old 1.0 + 1.2 + 0.8 held-tail is gone.)
    if m_koroseDomeRef != None
        m_koroseDomeRef.Disable(true)   ; engine alpha fade-out (async — doesn't block)
    endif
    if cachedKoroseWthr != None && m_preKoroseWeather != None
        m_preKoroseWeather.SetActive(true, true)   ; brief accelerated transition back to the pre-Korose weather
    endif
    m_koroseImodOwned = false
    ImageSpaceModifier.RemoveCrossFade(0.8)   ; the ~25% darken layer eases out
    ReleasePlayerRoot(Caster)   ; RELEASE NOW — the fade below runs in the background; player is free during it

    Utility.Wait(1.2)   ; TUNABLE — pace the hard Delete + weather release so the fade isn't cut short (player already free, NOT held)

    if !ContinueBankai(Caster)

        return

    endif
    ; Force-complete the cached pre-Korose weather then release the override, so nothing lingers mid-transition
    ; (keeps the 2026-07-05 no-multi-minute-linger fix — the snap just lands at the END of the short fade).
    if cachedKoroseWthr != None
        if m_preKoroseWeather != None
            m_preKoroseWeather.ForceActive(true)   ; guarantee completion — no lingering mid-transition
        endif
        m_koroseWeatherOwned = false
        Weather.ReleaseOverride()
        m_preKoroseWeather = None
    endif
    ; DOME teardown (pairs with the PlaceAtMe at the darken-IN) — hard-delete after the fade has rendered.
    if m_koroseDomeRef != None
        m_koroseDomeRef.Delete()
        m_koroseDomeRef = None
    endif

    ; Korose is the ultimate — end Bankai. (RE-ENABLED 2026-06-30, user)
    DoCleanup(Caster)
EndFunction

; T3: Buto: Renjin — immobilize-then-flurry. Player roots in place and cannot defend
; (fighting off → the sword holsters during the channel; REVIEW vs sword-out), and the
; blade cannot extend for the whole duration (butoRenjinActive guards the extend branch).
; After a brace, a rapid barrage of forward Shinso energy thrusts fires (cachedBankaiProjSpell,
; Aimed — carries its own 9999/hit damage and can miss; REVIEW balance). Free to recast;
; the cost is the ~3s immobile/defenceless window.
Function ServiceButo(Actor Caster)
    butoRenjinActive = true   ; blocks blade extension for the whole technique
    bloodNodeIdx = 0   ; reset the blood node cycle for this cast

    ; Audio STEP 1 — fires the INSTANT Buto activates: KSNY voice line + overarching renjin SFX
    if cachedKsnyVoice != None
        cachedKsnyVoice.Play(Caster)
    endif
    if cachedButoRenjinSound != None
        cachedButoRenjinSound.Play(Caster)
    endif

    ; Immobilize: SetDontMove ALONE (no DisablePlayerControls) so NPCs keep ATTACKING the rooted player.
    ; Fighting was never disabled anyway → the Shinso blade stays VISIBLE during the channel. (user 2026-06-22b)
    m_playerRooted = true
    Caster.SetDontMove(true)

    ; Brace FIRST, then read the aim (user 2026-06-20 "lock at end of brace"): the player is bolted but can
    ; still rotate the blade during these 2s (VR), so snapshotting the direction at the END of the brace
    ; makes the cone fire where the blade points at the MOMENT it unleashes, not where it pointed at cast.
    ; (The held blade is still visible through the brace — aim with it — then hides when the cone spawns.)
    StopButoAmbientSlash() ; clean any saved emitters; create no new ones
    Utility.Wait(2.0)   ; TUNABLE — brace before it fires (Ikorose-style)
    if !ContinueBankai(Caster)
        return
    endif

    ; Forward axis = the ACTUAL BLADE direction, read from the WEAPON node's world rotation matrix
    ; (column 1 = the weapon's local +Y / length axis), horizontal-projected. This is the SAME source
    ; the working Bankai beam (DoPiercingScan) uses. GetAngleZ (body refr yaw) is unreliable in VR — it
    ; does NOT track where you point the sword and it drifts with world facing; the static fan exposed
    ; that (cyclone fired off the body angle, varying N/E/S/W, instead of off the blade). Fall back to
    ; GetAngleZ only if the node read fails or the blade is near-vertical (degenerate horizontal proj).
    float[] wm = new float[9]
    bool wmOk = NetImmerse.GetNodeWorldRotationMatrix(Caster, "WEAPON", wm, false)
    float bfx = wm[1]
    float bfy = wm[4]
    float bhoriz = Math.Sqrt(bfx * bfx + bfy * bfy)
    float fdx = 0.0
    float fdy = 0.0
    float fdz = 0.0      ; vertical aim component — the lane PITCHES with the blade now (user 2026-07-07)
    float elevDeg = 0.0  ; clamped blade elevation (deg, + = up) — also pitches the visual cone ACTI
    if wmOk && bhoriz > 0.1
        fdx = bfx / bhoriz
        fdy = bfy / bhoriz
        ; PITCH TRACKING (user 2026-07-07): keep the blade's vertical component so the lane follows
        ; up/down aim, CLAMPED to +/-butoPitchClampDeg (playability call, not a technical limit: covers
        ; steep slopes/stairs, forbids straight-up/down lanes). Math.Sin/Cos take DEGREES
        ; (kb-papyrus-math-degrees); Atan2Deg is the same helper the legacy fan's elevation used.
        elevDeg = Atan2Deg(wm[7], bhoriz)
        if elevDeg > butoPitchClampDeg
            elevDeg = butoPitchClampDeg
        elseif elevDeg < -butoPitchClampDeg
            elevDeg = -butoPitchClampDeg
        endif
        float cosE = Math.Cos(elevDeg)
        fdz = Math.Sin(elevDeg)
        fdx = fdx * cosE   ; re-scale so (fdx,fdy,fdz) stays a UNIT vector; the fdx/fdy RATIO (=> headingZ) is unchanged
        fdy = fdy * cosE
    else
        float aimZf = Caster.GetAngleZ()
        fdx = Math.Sin(aimZf)
        fdy = Math.Cos(aimZf)
    endif
    float ox = Caster.GetPositionX()
    float oy = Caster.GetPositionY()
    float oz = Caster.GetPositionZ()

    ; Push the lane ORIGIN out in front of the player (along the snapshotted forward) so the damage
    ; zone never sits on/near the player — this is what fixed the self-knockback. TUNABLE standoff.
    float butoStandoff = 10.0
    ox = ox + fdx * butoStandoff
    oy = oy + fdy * butoStandoff

    ; Audio STEP 2 — Buto voice, right as the barrage begins (just after the brace)
    if cachedButoVoice != None
        cachedButoVoice.Play(Caster)
    endif


    ; === BUTO CYCLONE (iteration 3 — ENGINE-ANIMATED streak-cone) ===
    ; Replaces the 18-blade STATIC fan: ONE placed Activator (ShinsoButoSpinnerSpike 0x8B3 →
    ; butoSpinnerSpike.nif = 8 Shinso-blade streaks fanned into a forward cone, each doing a fast,
    ; phase-STAGGERED forward-back THRUST via a SpecialIdle NiControllerSequence). SpecialIdle
    ; AUTO-LOOPS on a placed ACTI with zero scripting (kb-spinning-effect-nif), so the engine animates
    ; it at framerate (90Hz) — the shimmer Papyrus can't make (Wait floor ~3Hz). Placed at the WEAPON
    ; bone (apex at the sword), oriented so the cone's +Y opens along the snapshotted blade-forward
    ; (fdx,fdy) — the SAME axis the damage cone (ButoConePulse) uses, so visual and damage line up.
    ; Held through the barrage, then Disable+Delete. (cachedButoBladeStat / OrientFan retired here;
    ; mirror to the shared Shinso/ShinsoJCE script deferred until the look locks.)
    float hx = NetImmerse.GetNodeWorldPositionX(Caster, "WEAPON", false)
    float hy = NetImmerse.GetNodeWorldPositionY(Caster, "WEAPON", false)
    float hz = NetImmerse.GetNodeWorldPositionZ(Caster, "WEAPON", false)
    if hx == 0.0 && hy == 0.0 && hz == 0.0
        hx = ox
        hy = oy
        hz = oz + 50.0
    endif
    ; Heading (deg) whose local +Y points along (fdx,fdy): theta = atan2(fdx, fdy). Math.Atan is in
    ; DEGREES (kb-papyrus-math-degrees). +Y/north = 0, increasing toward +X — matches SetAngle Z.
    float headingZ = 0.0
    if fdy > 0.0
        headingZ = Math.Atan(fdx / fdy)
    elseif fdy < 0.0
        headingZ = Math.Atan(fdx / fdy) + 180.0
    elseif fdx >= 0.0
        headingZ = 90.0
    else
        headingZ = -90.0
    endif
    m_butoConeRef = None
    if cachedButoConeActi != None
        ; Spawn DISABLED (4th arg true) so it doesn't flash at the player's feet (the old "foot
        ; blade"); position + orient while hidden, then Enable -> 3D loads -> SpecialIdle auto-plays.
        ; PlayGamebryoAnimation is belt-and-suspenders for the runtime-Enable path (harmless if the
        ; sequence is already auto-looping).
        m_butoConeRef = Caster.PlaceAtMe(cachedButoConeActi, 1, false, true)
        if m_butoConeRef != None
            m_butoConeRef.SetPosition(hx, hy, hz)
            ; CORRECT cone orientation (empirically mapped 2026-07-09 via the ShinsoDiag4 probe): Skyrim SetAngle
            ; gives forward(+Y) = (sin az, cos az·cos ax, -sin ax·cos az) — pitch (ax) is ENTANGLED with facing (az),
            ; so the naive SetAngle(-elevDeg,0,heading) pitched right only at north (inverted at S, none at E/W).
            ; Invert that map for our clamped aim vector (fdx,fdy,fdz): C=±|cos az| with sign(C)=sign(fdy),
            ; az=atan2(fdx,C), ax=atan2(-fdz/C, fdy/C). Now the visual cone pitches correctly at ANY facing
            ; (matches the damage lane, which already used fdz directly). [[kb-skyrim-setangle-pitch-facing]]
            float coneC = Math.Sqrt(fdy * fdy + fdz * fdz)
            if fdy < 0.0
                coneC = coneC * -1.0
            endif
            float coneAz = Atan2Deg(fdx, coneC)
            float coneAx = 0.0
            if coneC != 0.0
                coneAx = Atan2Deg((fdz * -1.0) / coneC, fdy / coneC)
            endif
            m_butoConeRef.SetAngle(coneAx, 0.0, coneAz)   ; facing-independent pitch (replaces the entangled elevDeg/headingZ euler)
            m_butoConeRef.Enable(false)
            ; Guard the belt-and-suspenders anim kick: right after Enable the 3D usually isn't loaded yet,
            ; and PlayGamebryoAnimation on a no-3D ref logs "has no 3d…" (7x in the 06-18 logs). SpecialIdle
            ; AUTO-loops on the placed ACTI regardless ([[kb-spinning-effect-nif]]), so skipping is harmless.
            if m_butoConeRef.Is3DLoaded()
                m_butoConeRef.PlayGamebryoAnimation("SpecialIdle")
            endif
        endif
    endif

    ; HIDE THE HELD BLADE — the blade "becomes" the cone of streaks, so only hilt+guard remain in hand
    ; for the technique (user 2026-06-17). Both Buto-time weapons' 1P NIFs split the blade into its own
    ; node(s): EXTENDED (bladessword1.nif) = "ShinsoBlade"; BASE/SEALED (1stpersonShinsoBlade.nif) =
    ; "ShinsoBlade" + "ShinsoBladeX". Scale both to 0 (no-op if absent) -> blade vanishes, hilt/guard
    ; (AkaviriKatana:0 / 1stPersonAkaviriKatana:0) stay. firstPerson=false matches the working WEAPON-node
    ; reads above (kb-weapon-extend-animation: 1P weapon nodes ARE addressable in VR). Restored at teardown.
    m_butoBladeHidden = true
    NetImmerse.SetNodeScale(Caster, "ShinsoBlade", 0.0, false)
    NetImmerse.SetNodeScale(Caster, "ShinsoBladeX", 0.0, false)

    ; REAL-TIME-bounded barrage: loop until butoDuration WALL-CLOCK seconds pass, NOT a fixed Wait-count.
    ; Utility.Wait drifts with VM load ([[kb-form-swap-vm-load]]), so a fixed pulse count ran ~2x too long;
    ; anchoring to GetCurrentRealTime makes the duration (and the cone's on-screen time, since the cone is
    ; enabled for the loop) stable regardless of framerate. (user 2026-06-17: target ~2s.)
    float butoDmgDuration = 4.0   ; TUNABLE — real-time seconds the DAMAGE barrage runs (user 2026-06-18: 4s)
    float butoVisDuration = 4.0   ; TUNABLE — real-time seconds the CONE stays visible (>= dmg dur). Now
                                  ; equal to dmg dur = exactly one 4s NIF loop, damage runs the whole time.
    m_butoNative = false
    if SKSE.GetPluginVersion("ShinsoNative") >= 1
        m_butoNative = ShinsoNative.GetVersion() >= 4
    endif
    m_butoNativeOwned = m_butoNative
    m_butoOwed = m_butoNative && SKSE.GetPluginVersion("ShinsoNative") >= 7
    m_butoTick = m_butoNative && SKSE.GetPluginVersion("ShinsoNative") >= 8
    m_butoTickBloodCap = 6
    if m_butoTick && SKSE.GetPluginVersion("ShinsoNative") >= 9
        m_butoTickBloodCap = 32
    endif
    m_butoFdx = fdx
    m_butoFdy = fdy
    if !ContinueBankai(Caster)
        return
    endif
    float butoStart = Utility.GetCurrentRealTime()
    float lastTickT = butoStart
    int shots = 0
    while (Utility.GetCurrentRealTime() - butoStart) < butoDmgDuration && shots < 60
        float nowT = Utility.GetCurrentRealTime()
        ; pass dt (real seconds since the last tick) -> ButoConePulse deals DPS*dt, so the TOTAL over the
        ; window = DPS*butoDmgDuration regardless of how many ticks fit (the per-tick variance cancels) ->
        ; sampled damage still depends on VM scheduling and lane occupancy.
        ; doKnock every 3rd pulse only (~0.3s) — see ButoConePulse: re-pushing actors every ~0.1s tick
        ; churns the ragdoll world mid-get-up (AddRagdollToWorld/GetUpEnd Havok CTD vector). (user 2026-06-18)
        ; Z-origin = the weapon apex (hz) so the pitched lane matches the visual cone (the old 2D math
        ; never read its Z at all); fdz = the clamped vertical aim (pitch tracking, user 2026-07-07).
        ButoConePulse(Caster, ox, oy, hz, fdx, fdy, fdz, nowT - lastTickT, (shots % 3) == 0)
        lastTickT = nowT
        if m_butoNative
            ; deadline pacing: the pulse's own time counts toward the 0.1 s period, so cheap pulses really run ~10 Hz
            float butoWait = 0.10 - (Utility.GetCurrentRealTime() - nowT)
            if butoWait < 0.01
                butoWait = 0.01
            endif
            Utility.Wait(butoWait)
        else
            Utility.Wait(0.10)
        endif
        if !ContinueBankai(Caster)
            return
        endif
        shots += 1
    endwhile
    ButoFlushFlings(Caster, m_butoFdx, m_butoFdy)
    if m_butoNativeOwned
        ButoNativeEnd(Caster, true)
    endif
    ; VISUAL-ONLY tail — keep the (auto-looping) cone up until butoVisDuration, no more damage/blood.
    while (Utility.GetCurrentRealTime() - butoStart) < butoVisDuration
        Utility.Wait(0.1)
        if !ContinueBankai(Caster)
            return
        endif
    endwhile

    StopButoAmbientSlash()
    ; tear down the cyclone
    if m_butoConeRef != None
        m_butoConeRef.Disable()
        m_butoConeRef.Delete()
        m_butoConeRef = None
    endif

    ; RESTORE THE HELD BLADE (undo the hide above). Rest state = normal ShinsoBlade VISIBLE, white ShinsoBladeX
    ; HIDDEN (0.0001) — Mode A drives ShinsoBladeX for the extend, so it must go back to hidden, not 1.0, or the
    ; white blade lingers after a Buto. (Buto always runs retracted, so the matrix is already at rest/identity.)
    m_butoBladeHidden = false
    NetImmerse.SetNodeScale(Caster, "ShinsoBlade", 1.0, false)
    NetImmerse.SetNodeScale(Caster, "ShinsoBladeX", 0.0001, false)

    ; Back-end lockout — keep the player rooted + the power un-recastable for 2s AFTER the damage fires.
    Utility.Wait(2.0)   ; TUNABLE back-end cooldown
    if !ContinueBankai(Caster)
        return
    endif
    ; Discard any recast pressed during the channel/lockout so it can't immediately re-fire on release.
    if cachedButoRequested != None
        cachedButoRequested.SetValue(0)
    endif
    ; Un-root (SetDontMove alone now — no DisablePlayerControls to re-enable; fighting was never disabled).
    ReleasePlayerRoot(Caster)
    butoRenjinActive = false
EndFunction

; FLING the enemies caught by the JCE activation cut AWAY from the player. A KnockDown-Always force blast
; (ShinsoJCEKnockExpl) is placed via an XMarker on the PLAYER-SIDE of each enemy — engine knockdown that works
; at range (PushActorAway was Havok-LOD-limited, only staggered far foes). A min-range guard keeps the blast off
; the player. Uses the PO3 enumerator (same as ButoConePulse / DoPiercingScan). JCE's own damage is separate.
Function JCEKnockbackSweep(Actor Caster)
    ; A reality-splitting cataclysm is NOT subtle: one LOUD detection event at the player so every foe
    ; in earshot knows exactly where it came from (level 100 of 0-100; user 2026-07-04).
    Caster.CreateDetectionEvent(Caster, 100)
    ; === JCE KNOCKBACK — FULL runtime-switchable battery (this is the LAST code change; everything below is
    ;     selectable live via two globals, NO recompile/reload): `set ShinsoJCEKnockMode to N` / `set ShinsoJCEKnockForce to N`.
    ; Foes are UN-HELD (no Paralysis/EnableAI). Modes (force = ApplyHavokImpulse mag or PushActorAway force):
    ;   1 = RagdollInstant + ApplyHavokImpulse, NO exclude   (CONTROL = current/regressed: PLANCK grips -> flops)
    ;   2 = ApplyHavokImpulse only (no ragdoll), NO exclude
    ;   3 = PushActorAway, NO exclude
    ;   4 = AddIgnoredActor + RagdollInstant + ApplyHavokImpulse + RemoveIgnoredActor   (DEFAULT, the principled fix:
    ;       detach from PLANCK active ragdoll so ragdolledHitImpulseMultiplier(0.3)+doWarp can't eat the impulse;
    ;       reproduces the 2026-06-27 EnableAI-release window; Buto flings DEAD foes at force 50 the same way)
    ;   5 = AddIgnoredActor + PushActorAway + RemoveIgnoredActor
    ;   6 = AddIgnoredActor + ApplyHavokImpulse only (no ragdoll) + RemoveIgnoredActor
    ;   7 = lower PLANCK maxAllowedDistBeforeWarp->0.3 for the launch + RagdollInstant + ApplyHavokImpulse, restore
    ;       (tests the warp-threshold lever globally instead of per-actor exclude)
    ;   8 = engine KnockDown explosion (Fus-Ro-Dah path) placed player-side of each foe (ShinsoJCEKnockExpl 0x8B8)
    ; Is3DLoaded guard — impulse/ragdoll on a null-Havok actor = CTD ([[kb-vr-spawned-actor-havok-ctd]]).
    ; [[kb-jce-knockback-unsolved]] [[project_jce_freeze_pivot_2026-06-29]] (2026-06-29)
    float jceRange = 4000.0
    ; SHIPPING DEFAULT = the winning mechanism (mode 5 = AddIgnoredActor + PushActorAway + RemoveIgnoredActor,
    ; PushActorAway force ~15 — the pole/Buto-proven engine knockback, PLANCK-detached so 0.8.0 can't eat it).
    ; Globals still override live for tuning. (user-confirmed working 2026-06-30)
    float jceForce = 25.0   ; [DESCAFFOLD 2026-07-06] BAKED public value = the confirmed effective force.
    ; Personal's default is 15.0 overridden by GLOB 0x8BD (ShinsoJCEKnockForce=25). That global is NOT in the
    ; public ESP, so the override below no-ops to None and the DEFAULT stands — baking 25 here ships the correct
    ; force (a naive clone would silently ship 15). The override block is kept (harmless None-skip) for parity.
    if cachedJCEKnockForceGlob != None && cachedJCEKnockForceGlob.GetValue() > 0.0
        jceForce = cachedJCEKnockForceGlob.GetValue()
    endif
    int mode = 5   ; LOCKED to the confirmed-winning mechanism (AddIgnoredActor + PushActorAway + RemoveIgnoredActor).
                   ; We no longer switch mechanisms live, so the mode global (0x8C0) is REPURPOSED as the live
                   ; WAKE-SETTLE knob (read below into jceWakeSettle). Mode-battery branches 1-8 remain as dead code.
    bool usesExclude = (mode == 4 || mode == 5 || mode == 6)
    float px = Caster.GetPositionX()
    float py = Caster.GetPositionY()
    ; mode 7: lower PLANCK's warp threshold globally for the launch, restore at the end
    float savedWarp = -1.0
    if mode == 7
        savedWarp = PLANCK.GetSetting("maxAllowedDistBeforeWarp")
        PLANCK.SetSetting("maxAllowedDistBeforeWarp", 0.3)
        JDiag("[JCE2] mode7: maxAllowedDistBeforeWarp 0.3 (saved=" + savedWarp + ")")
    endif
    Actor[] hit = new Actor[24]
    m_jceHeldActors = hit
    m_jceHeldCount = 0
    m_jceExcludeOwned = usesExclude
    float[] preD = new float[24]   ; pre-push dist per foe — logged AFTER the push so the hot path stays lean
    int n = 0
    int i = 0
    ; jceWakeSettle: after we WAKE a foe (EnableAI true — restore havok if the flourish froze it with EnableAI(false))
    ; and RE-PIN it (SetDontMove true), give havok a moment to reinitialize BEFORE we clear the pin and push. The foe
    ; stays frozen-standing + PLANCK-detached during this window, so it can't reclaim or warp — this converts an
    ; EnableAI(false)-frozen foe into the SetDontMove+detached state we PROVED is pushable. TUNABLE: too short = havok
    ; not ready (no fling, the mode-4 race); too long = the foe visibly un-freezes/wanders before it flies. (2026-06-30)
    ; LIVE-TUNABLE via the repurposed mode global (0x8C0) as CENTISECONDS — `set ShinsoJCEKnockMode to 60` -> 0.60s,
    ; `to 40` -> 0.40s (no reload). Values >= 30 are read as the settle; anything smaller (a leftover mode number)
    ; falls back to the default. Default 0.4 (glide bug that motivated 0.5 is FIXED by the freeze-time pin;
    ; 0.4 tested clean). (user 2026-07-01)
    float jceWakeSettle = 0.4
    if cachedJCEKnockModeGlob != None && cachedJCEKnockModeGlob.GetValue() >= 30.0
        jceWakeSettle = cachedJCEKnockModeGlob.GetValue() / 100.0
    endif
    ; --- PASS 1: collect in-range foes; WAKE + RE-PIN + PLANCK-detach (no push yet). ---
    ; LOD-TIER UNION (2026-07-06): level 0 alone silently MISSES actors the engine bumped from its
    ; high-process budget in a busy cell — a frost troll standing next to a swept foe was never
    ; enumerated at all (zero push attempts, zero log entries). Tiers are exclusive, so also sweep
    ; level 1 (middle-high — still full-AI); no dedup needed. Same fix applied in ButoConePulse /
    ; DoPiercingScan / the Shikai scan, which all shared this enumeration hole.
    float tSweep0 = Utility.GetCurrentRealTime()   ; [PUSHBATCH 2026-10-18] timing, logged after the push
    int lodPass = 0
    while lodPass < 2
    Actor[] foes = PO3_SKSEFunctions.GetActorsByProcessingLevel(lodPass)
    i = 0
    while i < foes.Length
        Actor f = foes[i]
        if f != None && f != Caster && !f.IsDead() && f.Is3DLoaded() && !f.IsPlayerTeammate()
            if Caster.GetDistance(f) <= jceRange && n < 24
                ; ORDER MATTERS (2026-07-01, trace-verified): pin + PLANCK-detach BEFORE EnableAI(true). Waking
                ; first left frames where the foe was AI-on and PLANCK-registered (the documented re-register
                ; warp-to-attack-position window). With this ordering the trace showed ZERO movement through
                ; freeze, wake, and settle. No logging in this pass — it's latency-critical (push lands sooner).
                hit[n] = f
                m_jceHeldCount = n + 1
                f.SetDontMove(true)     ; pin (no-op if the freeze already pinned it)
                if usesExclude
                    PLANCK.AddIgnoredActor(f)   ; detach from PLANCK BEFORE the wake — no re-register window
                endif
                f.EnableAI(true)        ; now wake havok; foe is pinned + detached, nothing can move it
                ; the JCE cut IS an assault — crime/bounty (NO StartCombat for JCE per user 2026-07-04:
                ; the loud detection event below + the alarm let them react naturally)
                if !f.IsInCombat()
                    f.SendAssaultAlarm()    ; real CRIME (bounty + witnesses) — engine's own "player assaulted me"
                    ; RESTORED 2026-07-06 (user): StartCombat only ATTEMPTS combat — the engine's own
                    ; Confidence AV then runs the fight-or-flight calc (Cowardly always flees, Average flees
                    ; if outmatched, Foolhardy never flees; flee needs damage first). So this does NOT force a
                    ; wounded weakling to suicidally attack — it just makes them ACKNOWLEDGE the assault instead
                    ; of ignoring a point-blank cataclysm; the weak then flee, the strong/foolhardy fight. (CK wiki)
                    if !Caster.IsDead() && !f.IsDead()
                        f.StartCombat(Caster)
                    endif
                endif
                float dx = f.GetPositionX() - px
                float dy = f.GetPositionY() - py
                preD[n] = Math.Sqrt(dx * dx + dy * dy)
                hit[n] = f
                n += 1
            endif
        endif
        i += 1
    endwhile
    lodPass += 1
    endwhile
    float tPass1 = Utility.GetCurrentRealTime()
    ; --- SETTLE: havok reinit window (foes pinned + PLANCK-detached → frozen in place, no reclaim/warp). ---
    Wait(jceWakeSettle)
    if !ContinueBankai(Caster)
        return
    endif
    ; [PUSHBATCH 2026-10-18] One native call issues every knockback (ShinsoNative.dll). Ask SKSE first so a
    ; missing DLL never calls an unbound native. Pin release stays per-foe below; the per-foe push is skipped.
    bool nativePush = false
    if mode == 5 && SKSE.GetPluginVersion("ShinsoNative") >= 1
        nativePush = ShinsoNative.GetVersion() >= 1
    endif
    float tPass2 = Utility.GetCurrentRealTime()
    ; --- PASS 2: RELEASE the pin and FLING each foe by the selected mechanism (radial, away from the player). ---
    i = 0
    while i < n
        Actor f = hit[i]
        if f != None && f.Is3DLoaded() && !f.IsDead()
            float dx = f.GetPositionX() - px
            float dy = f.GetPositionY() - py
            float hlen = Math.Sqrt(dx * dx + dy * dy)
            if hlen < 1.0
                hlen = 1.0   ; foe ~on top of the player — avoid div-by-zero
            endif
            float ux = dx / hlen
            float uy = dy / hlen
            f.SetDontMove(false)   ; clear the pin — foe is now the proven-pushable (havok-live, PLANCK-detached) state
            if nativePush
                ; pushed together after this loop
            elseif mode == 3 || mode == 5
                Caster.PushActorAway(f, jceForce)
            elseif mode == 2 || mode == 6
                f.ApplyHavokImpulse(ux, uy, 0.3, jceForce)
            elseif mode == 8
                ; engine KnockDown explosion ~150u player-side of the foe so the blast flings it AWAY;
                ; hlen>450 keeps the player out of the blast radius.
                if cachedJCEKnockExpl != None && cachedJCEKnockMarker != None && hlen > 450.0
                    ObjectReference mk = Caster.PlaceAtMe(cachedJCEKnockMarker, 1, false, false)
                    if mk != None
                        mk.SetPosition(f.GetPositionX() - ux * 150.0, f.GetPositionY() - uy * 150.0, f.GetPositionZ() + 40.0)
                        mk.PlaceAtMe(cachedJCEKnockExpl)
                        mk.Delete()
                    endif
                endif
            else
                ; modes 1, 4, 7 — RagdollInstant + ApplyHavokImpulse
                Debug.SendAnimationEvent(f, "RagdollInstant")
                f.ApplyHavokImpulse(ux, uy, 0.3, jceForce)
            endif
        endif
        i += 1
    endwhile
    int nativePushed = -1
    float tPush0 = Utility.GetCurrentRealTime()
    if nativePush
        nativePushed = ShinsoNative.PushBatch(Caster, hit, jceForce)   ; never replayed on a short count
    endif
    float tPush1 = Utility.GetCurrentRealTime()
    JDiag("[JCE2] FIRED force=" + jceForce + " settle=" + jceWakeSettle + " n=" + n + " native=" + nativePush + " nativePushed=" + nativePushed)
    DTrace("[SHINSO-PUSHBATCH] native=" + nativePush + " pushed=" + nativePushed + " n=" + n + " pass1=" + ((tPass1 - tSweep0) * 1000.0) as int + "ms release=" + ((tPush0 - tPass2) * 1000.0) as int + "ms push=" + ((tPush1 - tPush0) * 1000.0) as int + "ms sweepToPush=" + ((tPush1 - tSweep0) * 1000.0) as int + "ms")
    ; Free the player after the pushes, one explicit second before PLANCK recovery ends.
    ; Keep enemy exclusion/settling unchanged so PLANCK cannot reclaim a fresh launch.
    ReleasePlayerRoot(Caster)
    ; Post-push recovery/logging continues with player movement already restored.
    Wait(1.0)
    if !ContinueBankai(Caster)
        return
    endif
    i = 0
    while i < n
        Actor f = hit[i]
        if f != None
            float dx2 = f.GetPositionX() - px
            float dy2 = f.GetPositionY() - py
            float postDist = Math.Sqrt(dx2 * dx2 + dy2 * dy2)
            JDiag("[JCE2] RESULT " + f + " pre=" + (preD[i] as int) + " post=" + (postDist as int) + " pos=(" + (f.GetPositionX() as int) + "," + (f.GetPositionY() as int) + ")")
            if usesExclude
                PLANCK.RemoveIgnoredActor(f)
            endif
        endif
        i += 1
    endwhile
    ReleaseJCEActors()
    if mode == 7 && savedWarp > 0.0
        PLANCK.SetSetting("maxAllowedDistBeforeWarp", savedWarp)
    endif
EndFunction

Function JCEKnockbackSweep_DISABLED(Actor Caster)
    ; Fling the JCE-cut foes AWAY from the player, as close to the cut/unfreeze as the engine physically allows.
    ; Two hard truths, both DevBench-proven live 2026-06-28 ([[kb-planck-knockback-conflict]]):
    ;  (1) PLANCK 0.8.0 active ragdoll EATS a raw PushActorAway (clamps to ~280u / warps it back). FIX:
    ;      PLANCK.AddIgnoredActor(f) pulls the actor OUT of active ragdoll so the push is clean vanilla physics.
    ;      The exclusion needs ~1s to settle, so we PRE-EXCLUDE while the foes are still FROZEN (entered ~3.0s,
    ;      mid-freeze) — the settle hides inside the freeze window for free.
    ;  (2) JCE freezes the foes with SetAV("Paralysis",1)+EnableAI(false) (zzz_ap05sFXsc_Timestop). A PARALYZED
    ;      actor is a ragdoll on the ground; PushActorAway is IGNORED until that ragdoll RECOVERS — and recovery
    ;      takes ~0.5s after Paralysis clears (proven: push at unfreeze +0.1-0.4s = 0-116u LOCKED, +0.5s = clean
    ;      ~3500u). Pushing BEFORE the unfreeze snaps the still-paralyzed body to the shoved spot on release = the
    ;      "teleport" bug. So we DON'T guess the unfreeze time (it varies / is later than the flourish length) —
    ;      we POLL for it (IsAIEnabled flips true at release), then wait jceRecoverWait for the ragdoll to recover.
    ; Net: push lands ~0.5s past the actual unfreeze — the tightest sync the paralysis-recovery floor permits.
    float jceRange = 4000.0           ; catch radius. TUNABLE
    float jceRecoverWait = 1.0        ; AFTER unfreeze: covers BOTH the 0.5s paralysis-recovery floor AND the RE-LOCK
                                      ; exclusion-settle (~1s) so the re-established AddIgnoredActor takes before the push. TUNABLE.
    float jceKnockForce = 25.0        ; default; overridden in-game by the ShinsoJCEKnockForce global (set it via console to tune live)
    if cachedJCEKnockForceGlob != None
        jceKnockForce = cachedJCEKnockForceGlob.GetValue()
    endif
    int mode = 1                      ; default; overridden by ShinsoJCEKnockMode (switch the knockback MECHANISM live via console)
    if cachedJCEKnockModeGlob != None
        mode = cachedJCEKnockModeGlob.GetValue() as int
    endif
    bool usesPush = (mode >= 1 && mode <= 3)   ; modes that PushActorAway
    bool usesExclude = usesPush || mode == 5   ; modes that AddIgnoredActor from PLANCK (push modes 1-3 + mode-5 exclude+explosion)

    ; === TEMP DIAGNOSTIC 2026-06-28 ([JCE2]) — ungated Debug.Trace to capture JCE's REAL timeline in-game (my
    ;     hand-made DevBench sims didn't match). Logs each foe's frozen/paralysis state at collect (~4.0s), how long
    ;     the frozen foes take to unfreeze, and each foe's pos+paralysis at push + after. STRIP once diagnosed. ===
    JDiag("[JCE2] === SWEEP ENTER mode=" + mode + " force=" + jceKnockForce + " (script ~4.0s after JCE cast) ===")
    ; --- collect valid foes in range; record which were FROZEN (AI off) so the poll waits on THOSE specifically ---
    Actor[] foes = PO3_SKSEFunctions.GetActorsByProcessingLevel(0)
    Actor[] hit = new Actor[24]
    bool[] wasFrozen = new bool[24]
    int n = 0
    int i = 0
    while i < foes.Length
        Actor f = foes[i]
        ; Is3DLoaded guard — push on a null-Havok actor = CTD ([[kb-vr-spawned-actor-havok-ctd]]).
        ; NO IsHostileToActor filter — it's false for most creatures (aggression != hostile faction).
        if f != None && f != Caster && !f.IsDead() && f.Is3DLoaded() && !f.IsPlayerTeammate()
            if Caster.GetDistance(f) <= jceRange && n < 24
                hit[n] = f
                wasFrozen[n] = !f.IsAIEnabled()
                JDiag("[JCE2] collect " + f + " AIon=" + f.IsAIEnabled() + " paralysis=" + f.GetActorValue("Paralysis") + " dist=" + (Caster.GetDistance(f) as int))
                n += 1
            endif
        endif
        i += 1
    endwhile
    JDiag("[JCE2] collected n=" + n)

    ; --- pre-exclude every foe from PLANCK active ragdoll WHILE frozen (push modes only); settles during the freeze ---
    int k = 0
    if usesExclude
        while k < n
            PLANCK.AddIgnoredActor(hit[k])
            if mode == 2
                PLANCK.AddRagdollCollisionIgnoredActor(hit[k])
            endif
            k += 1
        endwhile
    endif

    ; --- POLL until every INITIALLY-FROZEN foe has unfrozen (AI back on). Per-foe tracking avoids the bug where a
    ;     single non-frozen foe in range made the old poll exit immediately and push everyone too early. ---
    float waited = 0.0
    bool allUnfrozen = false
    while !allUnfrozen && waited < 8.0
        allUnfrozen = true
        k = 0
        while k < n
            if hit[k] != None && !hit[k].IsDead() && wasFrozen[k] && !hit[k].IsAIEnabled()
                allUnfrozen = false
            endif
            k += 1
        endwhile
        if !allUnfrozen
            Wait(0.1)
            waited += 0.1
        endif
    endwhile
    JDiag("[JCE2] frozen foes unfroze: waited=" + waited + "s. mode=" + mode + " recover " + jceRecoverWait)
    ; --- mode-specific setup AFTER unfreeze, BEFORE the recover wait ---
    float savedStartDist = -1.0
    if usesExclude
        ; RE-LOCK: JCE's EnableAI(true) at unfreeze RE-REGISTERED the foes into PLANCK active ragdoll, CLEARING the
        ; collect-time exclusion. Without this re-exclude, PLANCK eats the push and warps the foe onto/behind the player.
        k = 0
        while k < n
            if hit[k] != None && !hit[k].IsDead()
                PLANCK.AddIgnoredActor(hit[k])
                if mode == 2
                    PLANCK.AddRagdollCollisionIgnoredActor(hit[k])
                endif
            endif
            k += 1
        endwhile
        if mode == 3
            savedStartDist = PLANCK.GetSetting("activeRagdollStartDistance")
            PLANCK.SetSetting("activeRagdollStartDistance", 0.0)
            JDiag("[JCE2] mode3: SetSetting activeRagdollStartDistance 0 (saved=" + savedStartDist + ")")
        endif
    endif
    if mode != 8
        Wait(jceRecoverWait)   ; mode 8 = the user's remembered working fix: push the INSTANT AI is back, NO recovery gap
    endif

    ; --- ACT per mode — log PLAYER pos + each foe's dist-to-player so DIRECTION is definitive: post-dist > pre-dist =
    ;     flung AWAY; all foes ending at one tight spot = the PLANCK warp/pile (the "ported to me" bug). ---
    float ppx = Caster.GetPositionX()
    float ppy = Caster.GetPositionY()
    JDiag("[JCE2] PLAYER@act=(" + (ppx as int) + "," + (ppy as int) + ") mode=" + mode + " force=" + jceKnockForce)
    k = 0
    while k < n
        Actor f = hit[k]
        if f != None && f.Is3DLoaded() && !f.IsDead()
            float ddx = f.GetPositionX() - ppx
            float ddy = f.GetPositionY() - ppy
            float preDist = Math.Sqrt(ddx * ddx + ddy * ddy)
            JDiag("[JCE2] PRE " + f + " preDistToPlayer=" + (preDist as int) + " pos=(" + (f.GetPositionX() as int) + "," + (f.GetPositionY() as int) + ") paralysis=" + f.GetActorValue("Paralysis"))
            ; JCE's cut IS an assault — register it (crime/bounty). NO StartCombat for JCE (user 2026-07-04):
            ; the sweep-level detection event (100) + the alarm reveal the player; foes react naturally.
            if !f.IsInCombat()
                f.SendAssaultAlarm()    ; real CRIME (bounty + witnesses report) — the engine's own "player assaulted me"
            endif
            if mode == 0
                ; baseline — fire nothing (observe natural behavior / confirm the push is the cause)
            elseif mode == 4 || mode == 5
                ; engine knockdown (modes 4 & 5): place the KnockDown-Always explosion ~150u on the PLAYER-SIDE of the
                ; foe so the blast flings it AWAY from the player; preDist>450 keeps the player outside the radius-300 blast.
                ; Mode 5 ALSO AddIgnoredActor'd the foe above → it's out of PLANCK active ragdoll, so the impulse isn't
                ; damped (mode 4 alone was weak on humanoids = PLANCK damping the ragdoll impulse). (user 2026-06-29)
                if cachedJCEKnockExpl != None && cachedJCEKnockMarker != None && preDist > 450.0
                    float ux = ddx / preDist
                    float uy = ddy / preDist
                    ObjectReference mk = Caster.PlaceAtMe(cachedJCEKnockMarker, 1, false, false)
                    if mk != None
                        mk.SetPosition(f.GetPositionX() - ux * 150.0, f.GetPositionY() - uy * 150.0, f.GetPositionZ() + 40.0)
                        mk.PlaceAtMe(cachedJCEKnockExpl)
                        mk.Delete()
                    endif
                endif
            elseif mode == 7
                ; AI-DISABLE WORKAROUND (user's prime suspect 2026-06-29): RAGDOLL the foe (knockdown) BEFORE the push
                ; so its just-re-enabled AI can't immediately path/snap it back to the player — that AI-reclaim is the
                ; convergence, NOT a physics warp. Mirrors Fus Ro Dah (which ragdolls). No PLANCK exclude (excluding ports them).
                Debug.SendAnimationEvent(f, "RagdollInstant")
                Caster.PushActorAway(f, jceKnockForce)
            elseif mode == 8
                ; USER'S REMEMBERED WORKING FIX (2026-06-29): re-enable AI + clear paralysis in the SAME breath as the
                ; push — the AI-disable + the ~1s recovery GAP is what lets the AI reclaim/warp the foe. Re-enabling the
                ; AI the instant before impact (no gap) beats the reclaim to the punch. No PLANCK exclude.
                f.EnableAI(true)
                f.SetActorValue("Paralysis", 0.0)
                Caster.PushActorAway(f, jceKnockForce)
            else
                ; modes 1/2/3 (excluded above) & 6 (no exclude) — plain PushActorAway
                Caster.PushActorAway(f, jceKnockForce)
            endif
        endif
        k += 1
    endwhile
    Debug.Notification("JCE sweep: mode " + mode + " on " + n)

    ; --- settle, log final pos, restore mode state + hand the foes back ---
    Wait(1.5)
    if mode == 3 && savedStartDist >= 0.0
        PLANCK.SetSetting("activeRagdollStartDistance", savedStartDist)
        JDiag("[JCE2] mode3: restored activeRagdollStartDistance=" + savedStartDist)
    endif
    k = 0
    while k < n
        if hit[k] != None
            float qdx = hit[k].GetPositionX() - ppx
            float qdy = hit[k].GetPositionY() - ppy
            JDiag("[JCE2] POST " + hit[k] + " postDistToPlayer=" + (Math.Sqrt(qdx * qdx + qdy * qdy) as int) + " pos=(" + (hit[k].GetPositionX() as int) + "," + (hit[k].GetPositionY() as int) + ")")
            if usesExclude
                PLANCK.RemoveIgnoredActor(hit[k])
                if mode == 2
                    PLANCK.RemoveRagdollCollisionIgnoredActor(hit[k])
                endif
            endif
        endif
        k += 1
    endwhile
    JDiag("[JCE2] === SWEEP DONE (mode " + mode + ") ===")
EndFunction

; Orient the cyclone fan: n placed blades, each fanned coneDeg off the locked forward axis F and
; evenly spaced in roll, the whole set rotated by spinDeg. F=(fdx,fdy,0); R=(rx,ry,0) horizontal-
; right; U=(0,0,1) world up. Math.Cos/Sin/Atan are DEGREES (kb-papyrus-math-degrees).
Function OrientFan(ObjectReference[] fan, int n, float hx, float hy, float hz, float fdx, float fdy, float rx, float ry, float spinDeg)
    ; FULL CONE restored 2026-06-14 (user): no up-tilt, no clip — show all blades as a true symmetric
    ; cone around the blade axis. The foot blade was the PlaceAtMe spawn flash (fixed via initiallyDisabled),
    ; NOT the down-pointing cone blades — so the lower blades dipping toward the ground ahead are fine/wanted.
    float butoTiltDeg = 0.0    ; TUNABLE — 0 = symmetric cone (was 15 up-tilt)
    float butoClipDeg = -90.0  ; TUNABLE — -90 = clip nothing (every blade renders; was 2.0)
    int i = 0
    while i < n
        if fan[i] != None
            ; FILLED cone, 18 blades (no center — it read as "from the feet"):
            ; 0-5 = 12° ring; 6-11 = 22° ring; 12-17 = 30° edge ring. Rings of 6, spaced 60° in roll.
            float coneDeg = 12.0
            float baseRoll = 0.0
            if i <= 5
                coneDeg = 12.0
                baseRoll = (i as float) * 60.0
            elseif i <= 11
                coneDeg = 22.0
                baseRoll = ((i - 6) as float) * 60.0
            else
                coneDeg = 30.0
                baseRoll = ((i - 12) as float) * 60.0
            endif
            float ct = Math.Cos(coneDeg)
            float st = Math.Sin(coneDeg)
            float phi = spinDeg + baseRoll
            float cp = Math.Cos(phi)
            float sp = Math.Sin(phi)
            float dx = ct * fdx + st * cp * rx
            float dy = ct * fdy + st * cp * ry
            float dz = st * sp
            float yaw = Atan2Deg(dx, dy)
            float horiz = Math.Sqrt(dx * dx + dy * dy)
            ; Bias the whole fan UP by butoTiltDeg, then HIDE any blade still at/below the horizon — a
            ; down-pointing 1500u blade from a hand-height origin rakes the ground and reads as "a blade
            ; out of the feet." (foot-blade fix 2026-06-14). elev > 0 = up; SetAngle pitch is positive-DOWN.
            float elev = Atan2Deg(dz, horiz) + butoTiltDeg
            if elev < butoClipDeg
                ; leave DISABLED (already is, from initiallyDisabled spawn) — never shown, no foot blade
            else
                fan[i].SetPosition(hx, hy, hz)
                fan[i].SetAngle(elev * -1.0, 0.0, yaw)
                fan[i].Enable(false)   ; reveal ONLY after positioning (no fade) — kills the spawn-at-feet flash
            endif
        endif
        i += 1
    endwhile
EndFunction

; Papyrus Math has no Atan2 — degrees, full quadrant handling (Math.Atan returns degrees).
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

; One Buto: Renjin pulse — damage + knockback every foe inside the forward cone. Origin
; (ox,oy,oz) + forward (fdx,fdy) are snapshotted at cast (no headset/sword tracking).
; Is3DLoaded-guarded: PushActorAway on a null-Havok (just-spawned/unloaded) actor = CTD.
Function ButoConePulse(Actor Caster, float ox, float oy, float oz, float fdx, float fdy, float fdz, float dt, bool doKnock)
    if m_butoNative
        ButoNativePulse(Caster, ox, oy, oz, fdx, fdy, fdz, dt, doKnock)
        return
    endif
    ; The barrage is deafening — LOUD detection event at the player (throttled to every-3rd pulse via
    ; doKnock, ~0.3s cadence; user 2026-07-04).
    if doKnock
        Caster.CreateDetectionEvent(Caster, 100)
    endif
    float butoDPS = 450.0       ; TUNABLE damage-PER-SECOND. Each tick deals butoDPS*dt, so the total over
                                ; the nominal full-window maximum = 450 x 4 = 1800. Actual sampled
                                ; damage can differ with VM delays and actor movement. This is the real fix for "damage was
                                ; variable" — change THIS number (not a per-pulse value) to set total damage.
    float butoDmg = butoDPS * dt
    float butoKnock = 1.5       ; TUNABLE knockback force (softened from 3 — was over-the-top)
    float butoCorpseImpulse = 50.0  ; TUNABLE kill-fling magnitude (ApplyHavokImpulse on the active ragdoll)
    ; SHAPE = forward LANE / cylinder (not a cone): constant lateral half-width butoHalfWidth, out to
    ; butoConeRange ahead of the (offset) origin. Catches the whole forward band; never balloons at range.
    ; LOD-TIER UNION (2026-07-06): sweep levels 0+1 — level 0 alone silently misses actors bumped from
    ; the engine's high-process budget in busy cells (see JCEKnockbackSweep note). Tiers exclusive.
    int lodPass = 0
    while lodPass < 2
    Actor[] foes = PO3_SKSEFunctions.GetActorsByProcessingLevel(lodPass)
    int i = 0
    while i < foes.Length
        if !bankaiRunning
            return
        endif
        Actor t = foes[i]
        ; NOTE: no !IsDead() in this guard — a corpse still lying in the cone keeps getting blood-shredded.
        if t != None && t != Caster && t != Game.GetPlayer() && t.Is3DLoaded()
            float vx = t.GetPositionX() - ox
            float vy = t.GetPositionY() - oy
            float vz = t.GetPositionZ() - oz                 ; Z counts now — the lane PITCHES with aim (user 2026-07-07)
            float fwd = vx * fdx + vy * fdy + vz * fdz       ; distance AHEAD along the (3D) aim axis
            float perpSq = (vx * vx + vy * vy + vz * vz) - fwd * fwd   ; RADIAL distance^2 from the axis (true 3D cylinder — also fixes the old infinite-vertical-slab: a dragon far overhead no longer counts as "in the lane")
            if fwd > 0.0 && fwd <= butoConeRange && perpSq <= (butoHalfWidth * butoHalfWidth)
                ; BLOOD-SHRED — re-tested EVERY pulse, so a foe that LEFT the cone (walked or got flung
                ; out) gets NOTHING. Applies to in-cone foes alive OR a corpse still in the zone, so a
                ; one-shot kill still racks up the full ~12 decals across the barrage.
                ; Cosmetic blood is limited to the existing knock cadence (~0.3s).
                ; Damage still runs every pulse; this avoids ~40 spray/impact/sound
                ; batches per actor competing with health processing in the VM.
                ; DAMAGE + KNOCKBACK/FLING — living foes only (a corpse just bleeds).
                if !t.IsDead()
                    ; KOROSE ELIGIBILITY — a foe struck by Buto: Renjin (while alive) becomes a Korose
                    ; finish candidate, exactly like a piercing-stab hit (see DoPiercingScan's mark). One
                    ; shared FormList (cachedKoroseMarkList); HasForm dedups despite Buto hitting many foes
                    ; many times across the barrage. Dead entries are filtered at Korose cast. (user 2026-06-18)
                    if cachedKoroseMarkList != None && !cachedKoroseMarkList.HasForm(t)
                        cachedKoroseMarkList.AddForm(t)
                    endif
                    if t.GetActorValue("Health") <= butoDmg
                        ; LETHAL pulse — fling on kill. A plain PushActorAway is async + discarded by a
                        ; same-frame death (why kills never flew), and impulsing a not-yet-ragdolled body
                        ; just shoves it rigidly. So: hold death open (StartDeferredKill) → activate the
                        ; ragdoll (RagdollInstant) → finalize death (EndDeferredKill) → impulse the now-
                        ; ACTIVE ragdoll. Modeled on DCO MomentumDeath (proven in this install).
                        float dx = t.GetPositionX() - Caster.GetPositionX()
                        float dy = t.GetPositionY() - Caster.GetPositionY()
                        float hlen = Math.Sqrt(dx * dx + dy * dy)
                        if hlen < 1.0
                            dx = fdx      ; degenerate (enemy atop player) → use the lane forward axis
                            dy = fdy
                            hlen = 1.0
                        endif
                        t.StartDeferredKill()
                        t.DamageActorValue("Health", butoDmg)
                        Debug.SendAnimationEvent(t, "RagdollInstant")
                        t.EndDeferredKill()
                        t.ApplyHavokImpulse(dx / hlen, dy / hlen, 0.3, butoCorpseImpulse)
                    else
                        ; SURVIVOR — engine ragdoll-knockdown away from the player, THROTTLED to every 3rd
                        ; pulse (doKnock). Pushing every ~0.1s tick re-ragdolled actors mid-get-up and
                        ; churned the Havok world (AddRagdollToWorld/GetUpEnd CTD family). Damage still
                        ; lands EVERY tick — only the physical shove is throttled. (user 2026-06-18)
                        if doKnock
                            Caster.PushActorAway(t, butoKnock)
                        endif
                        t.DamageActorValue("Health", butoDmg)
                        ; Buto's blades ARE an assault — DamageActorValue alone drains health without tagging the player
                        ; as attacker, so foes "react like the wind". Force aggro (matches the pole/swing StartCombat). (user 2026-06-29)
                        if !t.IsInCombat()
                            t.SendAssaultAlarm()    ; real CRIME (bounty + witnesses) — the missing "assault" piece
                            if !Caster.IsDead() && !t.IsDead()
                                t.StartCombat(Caster)   ; + instant aggro
                            endif
                        endif
                    endif
                endif
                if doKnock && t.Is3DLoaded()
                    ButoBloodHit(t)
                endif
            endif
        endif
        i += 1
    endwhile
    lodPass += 1
    endwhile
EndFunction

; ShinsoNative v4 pulse: ONE native call does lane discovery, Korose marking, damage, blocking, aggro and the
; per-tier knockdown/stagger rules (SPEC-v4 addendum), so a crowded pulse no longer costs frames per foe.
; Papyrus keeps the lethal fling sequence (same five calls as the legacy path) and the capped blood.
Function ButoNativePulse(Actor Caster, float ox, float oy, float oz, float fdx, float fdy, float fdz, float dt, bool doKnock)
    if !bankaiRunning
        return
    endif
    if m_butoTick
        ; v4.3: detection (every 3rd pulse), owed-time combat, blood on the nearest 6 (every 3rd pulse) and the
        ; lethal drain in ONE frame-synced call. Returns the lethals: full Papyrus fling sequence, or (native
        ; death) corpses that only need the impulse, which is latent and must run on this script's own stack.
        int tickBlood = 0
        if doKnock
            tickBlood = m_butoTickBloodCap
        endif
        m_butoLastDmg = 225.0
        ButoFlushFlings(Caster, fdx, fdy)
        Actor[] fallen = ShinsoNative.ProcessButoTick(Caster, ox, oy, oz, fdx, fdy, fdz, butoConeRange, butoHalfWidth, 450.0, 0.5, 7.0, true, cachedKoroseMarkList, tickBlood, cachedBloodIPDS, cachedSlashSound, cachedBloodSprayVFX, 0.4, doKnock, m_butoNativeDeath)
        if !bankaiRunning
            ButoNativeEnd(Caster, false)
            return
        endif
        int k = 0
        while k < fallen.Length
            ButoSimpleKill(fallen[k])
            k += 1
        endwhile
        return
    endif
    if doKnock
        Caster.CreateDetectionEvent(Caster, 100)   ; same ~0.3 s loud-barrage cadence as the legacy path
    endif
    if dt < 0.0
        dt = 0.0
    elseif dt > 0.15
        dt = 0.15
    endif
    float butoDmg = 450.0 * dt   ; same 450 DPS; capped so a stalled pulse never back-fills damage
    m_butoLastDmg = butoDmg
    int bloodCap = 0
    if doKnock
        bloodCap = 6             ; blood on the nearest 6 survivors, at the old ~0.3 s cosmetic cadence
    endif
    Actor[] hit
    if m_butoOwed
        ; v4.2: each foe is charged 450 DPS x its own time in the lane since its last charge (capped 0.5 s),
        ; so a late pulse collects the damage it owes instead of dropping it
        m_butoLastDmg = 225.0
        hit = ShinsoNative.ProcessButoPulseOwed(Caster, ox, oy, oz, fdx, fdy, fdz, butoConeRange, butoHalfWidth, 450.0, 0.5, 7.0, true, cachedKoroseMarkList, bloodCap)
    else
        hit = ShinsoNative.ProcessButoPulse(Caster, ox, oy, oz, fdx, fdy, fdz, butoConeRange, butoHalfWidth, butoDmg, 7.0, true, cachedKoroseMarkList, bloodCap)
    endif
    Actor[] dying = ShinsoNative.ProcessButoTakeLethal()
    if !bankaiRunning
        ButoNativeEnd(Caster, false)   ; cancelled during the call: DoCleanup already ended, so end what this pulse made
        return
    endif
    int i = 0
    while i < dying.Length
        ButoLethalFling(Caster, dying[i], fdx, fdy, butoDmg)
        i += 1
    endwhile
    if hit.Length > 0
        if SKSE.GetPluginVersion("ShinsoNative") >= 6
            ; v4.1: impact + slash + spray for every returned foe in ONE native call (GetVersion stays 4)
            bloodNodeIdx = ShinsoNative.ProcessButoBlood(hit, cachedBloodIPDS, cachedSlashSound, cachedBloodSprayVFX, 0.4, bloodNodeIdx)
        else
            i = 0
            while i < hit.Length
                if hit[i] != None && hit[i].Is3DLoaded()
                    ButoBloodHit(hit[i])
                endif
                i += 1
            endwhile
        endif
    endif
EndFunction

; End a native barrage: fling (normal end) or discard (cancel) any queued lethals, then the empty-lane call stops
; Shinso-started block cues and clears the native contact timers. Idempotent; safe without a live caster.
Function ButoNativeEnd(Actor Caster, bool processLethals)
    m_butoNativeOwned = false
    if SKSE.GetPluginVersion("ShinsoNative") < 1
        return
    endif
    if ShinsoNative.GetVersion() < 4
        return
    endif
    Actor[] dying = ShinsoNative.ProcessButoTakeLethal()
    if processLethals && Caster != None
        int i = 0
        while i < dying.Length
            ButoLethalFling(Caster, dying[i], m_butoFdx, m_butoFdy, m_butoLastDmg)
            i += 1
        endwhile
    endif
    if SKSE.GetPluginVersion("ShinsoNative") >= 7
        Actor[] ignoredOwed = ShinsoNative.ProcessButoPulseOwed(None, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 600.0, 0.0, 0.5, 4.0, false, None, 0)
    else
        Actor[] ignored = ShinsoNative.ProcessButoPulse(None, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 600.0, 0.0, 4.0, false, None, 0)
    endif
EndFunction

; v4.3 native death: the DLL already held death open, damaged, ragdolled and finished the kill; only the
; corpse impulse is left (latent native, so it runs here on the script's own stack). Same direction/force as
; ButoLethalFling; no IsDead guard, the target is a corpse by design.
; Buto kill (path C, A/B 2026-10-20): one engine Kill() naming the player (credit, normal death), then the corpse
; impulse on the NEXT pulse once the body is dead and ragdolled. Replaces the 5-call deferred-kill fling, which
; stalled the pulse loop ~5 frames per kill. Results: _CLAUDE_OUTPUT/shinso-buto-native-20261018/killab-C.
Function ButoSimpleKill(Actor t)
    if t == None || t.IsDead()
        return
    endif
    t.Kill(Game.GetPlayer())   ; engine death with the player named as killer (kill credit)
    ; Array-to-None casts fail in this VM; test length instead.
    if m_butoFlingQ.Length == 0
        m_butoFlingQ = new Actor[64]
        m_butoFlingN = 0
    endif
    if m_butoFlingN < 64
        m_butoFlingQ[m_butoFlingN] = t
        m_butoFlingN += 1
    endif
EndFunction

Function ButoFlushFlings(Actor Caster, float fdx, float fdy)
    if m_butoFlingQ.Length == 0
        m_butoFlingN = 0
        return
    endif
    int i = 0
    while i < m_butoFlingN && i < m_butoFlingQ.Length
        Actor t = m_butoFlingQ[i]
        m_butoFlingQ[i] = None
        if t != None && t.IsDead()
            ButoCorpseImpulse(Caster, t, fdx, fdy)
        endif
        i += 1
    endwhile
    m_butoFlingN = 0
EndFunction

Function ButoCorpseImpulse(Actor Caster, Actor t, float fdx, float fdy)
    if t == None || Caster == None
        return
    endif
    ; A dead body without loaded Havok must never receive an impulse.
    if !t.Is3DLoaded()
        return
    endif
    float dx = t.GetPositionX() - Caster.GetPositionX()
    float dy = t.GetPositionY() - Caster.GetPositionY()
    float hlen = Math.Sqrt(dx * dx + dy * dy)
    if hlen < 1.0
        dx = fdx
        dy = fdy
        hlen = 1.0
    endif
    t.ApplyHavokImpulse(dx / hlen, dy / hlen, 0.3, 50.0)
EndFunction

; Lethal Buto hit: the legacy fling-on-kill sequence (hold death open, ragdoll, finish death, impulse the ragdoll).
Function ButoLethalFling(Actor Caster, Actor t, float fdx, float fdy, float butoDmg)
    if t == None || Caster == None || t.IsDead()
        return
    endif
    float hp = t.GetActorValue("Health")
    if hp > butoDmg
        butoDmg = hp   ; judged lethal natively (block-halved damage counts); keep it lethal if Health moved since
    endif
    float butoCorpseImpulse = 50.0  ; same kill-fling magnitude as the legacy path
    float dx = t.GetPositionX() - Caster.GetPositionX()
    float dy = t.GetPositionY() - Caster.GetPositionY()
    float hlen = Math.Sqrt(dx * dx + dy * dy)
    if hlen < 1.0
        dx = fdx
        dy = fdy
        hlen = 1.0
    endif
    t.StartDeferredKill()
    t.DamageActorValue("Health", butoDmg)
    Debug.SendAnimationEvent(t, "RagdollInstant")
    t.EndDeferredKill()
    t.ApplyHavokImpulse(dx / hlen, dy / hlen, 0.3, butoCorpseImpulse)
EndFunction

; Blood-shred one in-cone foe — 2 engine blood decals at varied body nodes + a vanilla blade-vs-flesh
; slash sound. Called once per foe per pulse from ButoConePulse (already in-cone-gated), so 6 pulses x
; 2 = ~12 decals over the barrage. The blood IPCT itself is silent — the slash SOUN supplies the impact.
Function ButoBloodHit(Actor t)
    ; ONE slash per pulse — evenly spaced across the 8-pulse barrage (see ServiceButo cadence). Buto used
    ; to fire two at once per pulse, which read as double-taps; one-per-pulse gives a constant rhythm.
    if cachedBloodIPDS != None
        t.PlayImpactEffect(cachedBloodIPDS, ButoBloodNode(bloodNodeIdx), Utility.RandomFloat(-1.0, 1.0), Utility.RandomFloat(-1.0, 1.0), -0.3, 96.0, false, false)
        bloodNodeIdx += 1
        if cachedSlashSound != None
            cachedSlashSound.Play(t)
        endif
    endif
    ; ARTO blood-spray overlay (denser particle blood on top of the decal), once per pulse per foe
    if cachedBloodSprayVFX != None
        cachedBloodSprayVFX.Play(t, 0.4)
    endif
EndFunction

; Cycle body nodes so the blood spreads across the target rather than stacking on one spot.
string Function ButoBloodNode(int idx)
    int m = idx % 5
    if m == 0
        return "NPC Spine2 [Spn2]"
    elseif m == 1
        return "NPC L Clavicle [LClv]"
    elseif m == 2
        return "NPC R Clavicle [RClv]"
    elseif m == 3
        return "NPC Head [Head]"
    endif
    return "NPC Pelvis [Pelv]"
EndFunction

; (Buto cone-debug visualizer removed — mushroom markers gone.)

Function DoCleanup(Actor Caster, bool abFromFinish = false)
    m_bladeScanGeneration += 1
    if !bankaiRunning
        return
    endif
    bankaiRunning = false
    ; End native ownership before any cleanup that can yield or a legacy gate write.
    if m_bladeSession > 0
        ShinsoNative.ProcessBladeEnd(m_bladeSession)
        m_bladeSession = 0
    endif
    m_nativePlanckGate = false
    m_activationAcquiring = false
    if m_effectFinished
        abFromFinish = true
    endif
    if Caster == None
        Caster = m_sessionCaster
    endif
    if Caster == None
        Caster = Game.GetPlayer()
    endif
    if m_jceLaunchOwned && cachedJCEPower != None
        m_jceLaunchOwned = false
        Caster.DispelSpell(cachedJCEPower)
    endif
    ReleaseSequenceResources(Caster)
    ; abFromFinish: when DoCleanup runs FROM OnEffectFinish, the engine is already tearing the effect down and
    ; the script's native binding is gone — calling UnregisterForUpdate()/self.Dispel() then throws
    ; "no native object bound" (the log spam seen 2026-06-27 + a half-done teardown). Skip both native self-calls
    ; on that path; the engine performs them for us. All OTHER callers (OnUpdate end-conditions) keep doing them.
    if !abFromFinish
        UnregisterForUpdate()
    endif
    SetPlanckGate(false)  ; restore PLANCK melee gates in case Bankai ended while extended
    ; SAFETY: clear the Korose dome if Bankai ended mid-finisher (else a black occluder sphere stays stuck around
    ; the player). Normal Korose flow already Disable+Delete'd it and nulled the ref, so this is a no-op then.
    if m_koroseDomeRef != None
        m_koroseDomeRef.Disable()
        m_koroseDomeRef.Delete()
        m_koroseDomeRef = None
    endif
    if m_koroseImodOwned
        m_koroseImodOwned = false
        ImageSpaceModifier.RemoveCrossFade(0.8)
    endif
    if m_koroseWeatherOwned && cachedKoroseWthr != None
        if m_preKoroseWeather != None
            m_preKoroseWeather.ForceActive(true)   ; instant revert (Bankai ended mid-Korose guard)
        endif
        m_koroseWeatherOwned = false
        Weather.ReleaseOverride()
        m_preKoroseWeather = None
    endif
    if loopSoundInstance != -1
        Sound.StopInstance(loopSoundInstance)
        loopSoundInstance = -1
    endif
    if m_groundMarker != None
        m_groundMarker.Delete()   ; clear the persistent terrain-contact marker (feel pass #3)
        m_groundMarker = None
    endif
    if m_butoNativeOwned
        ButoNativeEnd(Caster, false)
    endif
    butoRenjinActive = false

    ; Bankai-only techniques teardown (T1): re-resolve defensively (non-auto module
    ; vars may be wiped on save/load), remove the granted powers, restore Shikai,
    ; clear request flags + the speared-target mark list.
    if cachedKorosePower == None
        cachedKorosePower = Game.GetFormFromFile(0x0008A0, pluginName) as Spell
    endif
    if cachedButoPower == None
        cachedButoPower = Game.GetFormFromFile(0x0008A2, pluginName) as Spell
    endif
    if cachedShikaiPower == None
        cachedShikaiPower = Game.GetFormFromFile(0x000840, pluginName) as Spell
    endif
    if cachedKoroseMarkList == None
        cachedKoroseMarkList = Game.GetFormFromFile(0x0008A6, pluginName) as FormList
    endif
    if cachedKoroseRequested == None
        cachedKoroseRequested = Game.GetFormFromFile(0x0008A4, pluginName) as GlobalVariable
    endif
    if cachedButoRequested == None
        cachedButoRequested = Game.GetFormFromFile(0x0008A5, pluginName) as GlobalVariable
    endif
    if cachedKorosePower != None && Caster.HasSpell(cachedKorosePower)
        Caster.RemoveSpell(cachedKorosePower)
    endif
    if cachedButoPower != None && Caster.HasSpell(cachedButoPower)
        Caster.RemoveSpell(cachedButoPower)
    endif
    if cachedShikaiPower != None && !Caster.HasSpell(cachedShikaiPower)
        Caster.AddSpell(cachedShikaiPower, false)
    endif
    if cachedKoroseRequested != None
        cachedKoroseRequested.SetValue(0)
    endif
    if cachedButoRequested != None
        cachedButoRequested.SetValue(0)
    endif
    if cachedKoroseMarkList != None
        cachedKoroseMarkList.Revert()
    endif

    ; Re-resolve form refs in case save/load wiped non-auto module vars mid-session.
    ; Per CLAUDE.md gotcha: non-auto properties don't restore from master on save/load.
    ; Without this, cleanup skips perk removal / weapon swap-back and leaks state forever.
    if m_staggerPerk == None
        m_staggerPerk = Game.GetFormFromFile(0x000872, pluginName) as Perk
    endif
    if m_bankaiBase == None
        m_bankaiBase = Game.GetFormFromFile(0x00086F, pluginName) as Weapon
    endif
    if m_bankaiExtended == None
        m_bankaiExtended = Game.GetFormFromFile(0x000862, pluginName) as Weapon
    endif
    if m_sealedWeapon == None
        m_sealedWeapon = Game.GetFormFromFile(0x000860, pluginName) as Weapon
    endif

    ; Remove stagger resist perk
    if m_staggerPerk != None && Caster.HasPerk(m_staggerPerk)
        Caster.RemovePerk(m_staggerPerk)
        DTrace("[SHINSO] Stagger resist perk removed")
    endif

    ; Reverse stat buffs
    Caster.ModAV("Health",  -100.0)
    Caster.ModAV("Magicka", -100.0)
    Caster.ModAV("Stamina", -100.0)
    Caster.ModAV("MagickaRate", -20.0)
    Caster.ModAV("StaminaRate", -20.0)
    DTrace("[SHINSO] Stat buffs removed")

    ; Restore enchantment on base form for future Bankai activations (persists at form level)
    Enchantment beamEnch = Game.GetFormFromFile(0x00086E, pluginName) as Enchantment
    if m_bankaiBase != None
        m_bankaiBase.SetEnchantment(beamEnch)
    endif

    if isEncumbered
        Caster.RestoreAV("CarryWeight", 9999.0)
        isEncumbered = false
    endif

    ; Unequip whichever form is currently equipped, remove both, re-equip sealed
    if extendedEquipped && m_bankaiExtended != None
        Caster.UnequipItem(m_bankaiExtended as Form, false, true)
    elseif m_bankaiBase != None
        Caster.UnequipItem(m_bankaiBase as Form, false, true)
    endif
    if m_bankaiBase != None
        Caster.RemoveItem(m_bankaiBase, 1, true, None)
    endif
    if m_bankaiExtended != None
        Caster.RemoveItem(m_bankaiExtended, 1, true, None)
    endif
    if m_sealedWeapon != None
        Caster.AddItem(m_sealedWeapon, 1, true)
        Caster.EquipItem(m_sealedWeapon, false, true)
    endif

    extendedEquipped = false
    ShinsoBankaiActive.SetValue(0)
    DTrace("[SHINSO] === BANKAI END ===")
    Debug.Notification("BANKAI OFF")

    ; Stop sustained aura. Cached ref may be wiped after save/load — re-resolve defensively.
    if cachedAuraEFSH == None
        cachedAuraEFSH = Game.GetFormFromFile(0x0005D608, "Skyrim.esm") as EffectShader
    endif
    if cachedAuraEFSH != None
        cachedAuraEFSH.Stop(Caster)
    endif

    ; Re-resolve in case module-level vars got wiped mid-session (long Bankai window
    ; spans save/load events). Same defensive pattern used for m_staggerPerk above.
    if cachedBankaiOffSound == None
        cachedBankaiOffSound = Game.GetFormFromFile(0x00087F, pluginName) as Sound
    endif
    if cachedBankaiOffSound != None
        cachedBankaiOffSound.Play(Caster)
    endif

    ; End the host MGEF instance — releases the script binding so the duration timer doesn't run idle.
    ; Skip when abFromFinish: the effect is ALREADY finishing (that's why OnEffectFinish fired), so Dispel() on
    ; the now-unbound script throws "no native object bound". The engine ends the effect for us in that path.
    if !abFromFinish
        self.Dispel()
    endif
EndFunction

; Active values are reasserted; release values come from the user's PLANCK INI.
; A live temporary override is never captured as a preference.
Function SetPlanckGate(bool openGate)
    ; Native session owns the gate; delayed Papyrus events must not overwrite it.
    if m_nativePlanckGate && m_bladeSession > 0
        return
    endif
    ; Never re-read disk settings in a swap/scan. Invalid baseline requires reactivation.
    if !ShinsoPlanckSettings.ValidBaseline(m_planckBaseline)
        DTrace("[SHINSO PLANCK] invalid disk baseline; gate unchanged")
        return
    endif
    bool applied = ShinsoPlanckSettings.ApplyGate(openGate, m_planckBaseline)
    if openGate
        m_planckGateOwned = true
        if !applied
            ; Close a partially applied open gate; retain obligation if release fails.
            m_planckGateOwned = !ShinsoPlanckSettings.ApplyGate(false, m_planckBaseline)
        endif
    else
        if !applied
            ; One retry: a failed restore would leave PLANCK's hit thresholds at 0.
            applied = ShinsoPlanckSettings.ApplyGate(false, m_planckBaseline)
        endif
        m_planckGateOwned = !applied
    endif
EndFunction

; Scans actors each tick and damages those inside the SWEPT WEDGE — the arc the blade
; swept between last tick's axis and this tick's. A fast swing's whole arc is covered
; (no inter-tick arc-over). Below the deadzone (slow aim / pointing) no wedge is built,
; so the blade only hits what it SWINGS through. The stab tick (first after extend) has
; no prior axis, so it uses a thin static pole for the initial pierce. engineZoneDist tiers
; the damage; per-target cooldown MGEF (cachedHitCooldownMGEF) gates damage frequency.
; Is3DLoaded guard: just-spawned / unloaded actors can have null Havok constraints —
; touching their physics body (damage death-ragdoll, PushActorAway) => ACCESS_VIOLATION CTD.
; Blade RETRACT (base form back in hand + effects). Called from the poll's release branch and right after the
; piercing scan, so a release during a scan retracts at once instead of a whole poll later (2026-10-19).
Function BankaiRetract(Actor Caster, float nowTime)
    ; NO UnequipItem — EquipItem alone in-hand-replaces (no sheathe+re-draw double sound); see extend branch.
    Caster.EquipItem(m_bankaiBase as Form, false, true)
    BankaiRetractEffects(Caster, nowTime)
EndFunction

; Blade RETRACT effects + state (no EquipItem): legacy BankaiRetract, or the v5 native swap event.
Function BankaiRetractEffects(Actor Caster, float nowTime)
    m_bladeScanGeneration += 1
    extendedEquipped = false
    lastSwapTime = nowTime
    if cachedBankaiRetractSound != None
        cachedBankaiRetractSound.Play(Caster)
    endif
    ; Re-attach persistent aura — see extend branch for rationale
    if cachedAuraEFSH != None
        cachedAuraEFSH.Play(Caster, 300.0)
    endif
    SetPlanckGate(false)  ; restore PLANCK melee gates — blade retracted
    if loopSoundInstance != -1
        Sound.StopInstance(loopSoundInstance)
        loopSoundInstance = -1
    endif
    DTrace("[SHINSO] Swapped to BASE form (trigger released)")
EndFunction

; Blade EXTEND effects + state (no EquipItem): legacy poll path after its EquipItem, or the v5 native swap event.
Function BankaiExtendEffects(Actor Caster, float nowTime)
    m_bladeScanGeneration += 1
    extendedEquipped = true
    lastSwapTime = nowTime
    firstScanAfterExtend = true   ; arm stab bonus for next DoPiercingScan tick
    hasPrevPose = false           ; drop any stale pre-extend axis so the first wedge is clean
    SetPlanckGate(true)   ; legacy fallback before cosmetics; native owner skips
    if cachedBankaiExtendSound != None
        cachedBankaiExtendSound.Play(Caster)
    endif
    ; Re-attach persistent aura — weapon swap clears active EFSH on actor in vanilla engine.
    ; Without this, the aura visibly drops after the first extend/retract.
    if cachedAuraEFSH != None
        cachedAuraEFSH.Play(Caster, 300.0)
    endif
    ; LOOP SOUND (re-enabled feel pass #1) — now an OWN positional+looping SOUN (ShinsoBladeHumSOUN,
    ; SNDR ONAM=SOMStereoRad09000, Looping=Loop), so Play(Caster) sets position cleanly (the old vanilla
    ; 0x5A6F7 was non-positional → "Unable to set position" spam that helped drive the 2026-06-27 freeze).
    ; StopInstance guard stops a prior instance before replay; retract + DoCleanup guards stop it on end.
    if cachedBankaiLoopSound != None
        if loopSoundInstance != -1
            Sound.StopInstance(loopSoundInstance)
        endif
        loopSoundInstance = cachedBankaiLoopSound.Play(Caster)
    endif
    DTrace("[SHINSO] Swapped to EXTENDED form (trigger pressed)")
EndFunction

; v5 native blade: the DLL watches the right trigger and does the base/long form swap itself (no 0.15 s poll);
; Papyrus keeps sounds, hum, aura, carry weight and scan. PluginInfo19 owns the PLANCK gate natively; older DLLs use Papyrus.
Function BladeNativeBegin(Actor Caster)
    m_bladeSession = 0
    if m_bladeNativeFailed || Caster == None || Caster != Game.GetPlayer() || m_bankaiBase == None || m_bankaiExtended == None
        return
    endif
    if SKSE.GetPluginVersion("ShinsoNative") < 12   ; v5.2: main-thread delivery via a message-only window (10/11 starved on SKSE worker drains)
        return
    endif
    RegisterForModEvent("ShinsoBladeSwap", "OnShinsoBladeSwap")
    int s = 0
    if SKSE.GetPluginVersion("ShinsoNative") >= 19 && ShinsoPlanckSettings.ValidBaseline(m_planckBaseline)
        s = ShinsoNative.ProcessBladeBeginPlanck(Caster, m_bankaiBase, m_bankaiExtended, m_planckBaseline[0], m_planckBaseline[1], m_planckBaseline[2], swapDebounce)
        m_nativePlanckGate = s > 0
        if s == -2
            ; PLANCK older than 0.8.0: keep the native trigger and let Papyrus own the gate.
            s = ShinsoNative.ProcessBladeBegin(Caster, m_bankaiBase, m_bankaiExtended, swapDebounce)
        endif
    else
        s = ShinsoNative.ProcessBladeBegin(Caster, m_bankaiBase, m_bankaiExtended, swapDebounce)
        m_nativePlanckGate = false
    endif
    if s > 0
        m_bladeSession = s
    endif
    DTrace("[SHINSO BLADE] native begin -> " + s)
EndFunction

; Native session health, once per tick. 0/negative = ended, unknown token (after a load), fault or replaced world:
; put the base blade back, undo extend effects, then start a fresh session (or stay legacy after a fault).
Function BladeNativeCheck(Actor Caster)
    int st = ShinsoNative.ProcessBladeState(m_bladeSession)
    if st > 0
        return
    endif
    DTrace("[SHINSO BLADE] native state " + st + "; reconciling")
    m_bladeSession = 0
    m_nativePlanckGate = false
    Caster.EquipItem(m_bankaiBase as Form, false, true)
    if extendedEquipped
        BankaiRetractEffects(Caster, GetCurrentRealTime())
    endif
    if st == -2
        m_bladeNativeFailed = true
    else
        BladeNativeBegin(Caster)
    endif
EndFunction

; Korose/Buto need the base blade. True = extended (or not yet confirmed base): refuse the technique.
bool Function BladeHoldForTechnique()
    if extendedEquipped
        return true
    endif
    m_bladeScanGeneration += 1
    if m_bladeSession > 0
        if !ShinsoNative.ProcessBladeSuspend(m_bladeSession, true)
            ShinsoNative.ProcessBladeSuspend(m_bladeSession, false)
            return true
        endif
    endif
    return false
EndFunction

Function BladeResumeAfterTechnique()
    if m_bladeSession > 0 && bankaiRunning
        ShinsoNative.ProcessBladeSuspend(m_bladeSession, false)
    endif
EndFunction

; SKSE mod event from the DLL after it issued a swap (numArg = session token, sender = the player).
Function OnShinsoBladeSwap(string eventName, string action, float token, Form sender)
    if m_bladeSession <= 0 || !bankaiRunning || (token as int) != m_bladeSession
        return
    endif
    Actor Caster = sender as Actor
    if Caster == None || Caster != Game.GetPlayer()
        return
    endif
    int st = ShinsoNative.ProcessBladeState(m_bladeSession)
    if action == "extend"
        ; reject unless the latest request is extended and not suspended (8) / ending (32) / latched (256)
        if st <= 0 || Math.LogicalAnd(st, 2) == 0 || Math.LogicalAnd(st, 296) != 0
            return
        endif
        if !extendedEquipped
            BankaiExtendEffects(Caster, GetCurrentRealTime())
        endif
    elseif action == "retract"
        if st < 0 || Math.LogicalAnd(st, 2) != 0
            return
        endif
        if extendedEquipped
            BankaiRetractEffects(Caster, GetCurrentRealTime())
        endif
    endif
EndFunction

; Existing scheduling retained, with per-extension cancellation checkpoints.
Function DoPiercingScan(Actor Caster)
    int scanGeneration = m_bladeScanGeneration
    int scanSession = m_bladeSession
    int scanStamp = 0
    if m_bladeScanNative && scanSession > 0
        scanStamp = ShinsoNative.GetBladeScanStamp(scanSession)
    endif
    RunPiercingScan(Caster, scanGeneration, scanSession, scanStamp)
EndFunction

bool Function BladeScanCurrent(int generation, int session, int stamp)
    if !bankaiRunning || m_effectFinished || !extendedEquipped || butoRenjinActive || generation != m_bladeScanGeneration || session != m_bladeSession
        return false
    endif
    if m_bladeScanNative && session > 0
        return stamp > 0 && ShinsoNative.GetBladeScanStamp(session) == stamp
    endif
    ; Older/missing DLL keeps local generation cancellation without new native calls.
    return true
EndFunction

Function RunPiercingScan(Actor Caster, int scanGeneration, int scanSession, int scanStamp)
    if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
        return
    endif
    Actor[] bloodTarget = new Actor[1]
    ; One player-facing confirmation per scan, reset for subsequent scans/extensions.
    bool confirmedFarHit = false
    ; --- Current WEAPON bone pose (Column 1 = blade axis) ---
    float[] rotMat = new float[9]
    bool rotOk = NetImmerse.GetNodeWorldRotationMatrix(Caster, "WEAPON", rotMat, false)
    if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
        return
    endif
    if !rotOk
        hasPrevPose = false
        return
    endif
    float curDx = rotMat[1]
    float curDy = rotMat[4]
    float curDz = rotMat[7]
    float curOx = NetImmerse.GetNodeWorldPositionX(Caster, "WEAPON", false)
    float curOy = NetImmerse.GetNodeWorldPositionY(Caster, "WEAPON", false)
    float curOz = NetImmerse.GetNodeWorldPositionZ(Caster, "WEAPON", false)

    if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
        return
    endif
    ; Finite subtraction yields zero; infinity/NaN yields NaN, which the VM's
    ; strict comparisons reject. Do this before consuming the first-stab flag.
    float poseCheck = (curDx - curDx) + (curDy - curDy) + (curDz - curDz)
    poseCheck += (curOx - curOx) + (curOy - curOy) + (curOz - curOz)
    float directionSq = curDx * curDx + curDy * curDy + curDz * curDz
    float directionCheck = directionSq - directionSq
    if !(poseCheck > -1.0 && poseCheck < 1.0 && directionSq > 0.000001 && directionCheck > -1.0 && directionCheck < 1.0)
        hasPrevPose = false
        return
    endif
    if hasPrevPose
        float previousCheck = (prevDx - prevDx) + (prevDy - prevDy) + (prevDz - prevDz)
        if !(previousCheck > -1.0 && previousCheck < 1.0)
            hasPrevPose = false
        endif
    endif

    if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
        return
    endif
    ; Capture-and-clear stab bonus flag. First scan tick after each extend grants
    ; 2x damage and uses a thin static pole (no prior axis for a wedge yet).
    bool isStab = firstScanAfterExtend
    firstScanAfterExtend = false

    ; --- Swing reconstruction (the wedge) ---
    ; Save last tick's axis (wp*), measure the swept angle to the current axis, and
    ; build the swing-plane normal n = prev x cur (the rotation axis of the swing).
    float wpx = prevDx
    float wpy = prevDy
    float wpz = prevDz
    float nx = 0.0
    float ny = 0.0
    float nz = 0.0
    float swingAngle = 0.0
    bool haveWedge = false
    if hasPrevPose
        float swingCos = wpx * curDx + wpy * curDy + wpz * curDz
        swingAngle = SafeAcos(swingCos, 0.0)
        nx = wpy * curDz - wpz * curDy
        ny = wpz * curDx - wpx * curDz
        nz = wpx * curDy - wpy * curDx
        float nlen = Math.Sqrt(nx * nx + ny * ny + nz * nz)
        if nlen > 0.0001
            nx = nx / nlen
            ny = ny / nlen
            nz = nz / nlen
            ; Deadzone: slow drift / pointing builds no wedge (no far-range hit).
            ; Stale clamp: a >max sweep in one tick is a frame-hitch, not a swing — discard.
            if swingAngle >= aimDeadzoneDeg && swingAngle <= aimMaxWedgeDeg
                haveWedge = true
            endif
        endif
    endif

    if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
        return
    endif
    ; Store this tick's axis for next tick (after saving prev into wp* above).
    prevDx = curDx
    prevDy = curDy
    prevDz = curDz
    hasPrevPose = true

    ; --- TERRAIN CONTACT (feel pass #3; flat-ground analytic — Stage 1) ---
    ; Dust + blade-in-earth scrape + controller rumble where the extended blade meets the ground.
    ; TERRAIN-CONTACT DUST REMOVED (user 2026-07-10): the flat-ground plane-crossing approach placed
    ; puffs on a "sphere" around the player, never at the real blade/world contact — unfixable without
    ; real geometry [[kb-papyrus-no-raycast-terrain-impacts]]. Replacement = invisible probe projectile
    ; (engine collision; ShinsoGroundProbeSpell) wired here once the Batch 4b burst tests pass.

    ; DTrace("[SHINSO PIERCE] scan_tick stab=" + isStab + " swingDeg=" + (swingAngle as int) + " wedge=" + haveWedge)

    ; ANY swing of the giant blade is too big to miss — emit a LOUD detection event while swinging,
    ; even on whiffs (user 2026-07-04). Throttled to 1/s; piggybacks the existing scan tick (no new hooks).
    if haveWedge
        float _swingRT = Utility.GetCurrentRealTime()
        if (_swingRT - lastSwingNoiseRT) >= 1.0
            lastSwingNoiseRT = _swingRT
            if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
                return
            endif
            Caster.CreateDetectionEvent(Caster, 100)
        endif
    endif

    ; NOTE: we always scan while extended — the narrow pole (part 1) is always live.
    ; The wedge (part 2) is added per-enemy only when haveWedge (swinging fast enough).

    int playerLevel = Game.GetPlayer().GetLevel()

    ; ============ TEMP DIAGNOSTICS — tick health (remove after tuning) ============
    float dgNow = GetCurrentRealTime()
    float dgTickMs = 0.0
    if diagLastTime > 0.0
        dgTickMs = (dgNow - diagLastTime) * 1000.0
    endif
    diagLastTime = dgNow
    ; DTrace("[SHINSO DIAG] tick ms=" + (dgTickMs as int) + " swingDeg=" + (swingAngle as int) + " actors=" + numActors)
    ; ============ END DIAGNOSTICS ============

    ; LOD-TIER UNION (2026-07-06): sweep levels 0+1 — level 0 alone silently misses actors bumped from
    ; the engine's high-process budget in busy cells (see JCEKnockbackSweep note). Tiers exclusive.
    int lodPass = 0
    while lodPass < 2
    Actor[] actors = PO3_SKSEFunctions.GetActorsByProcessingLevel(lodPass)
    int numActors = actors.Length
    int i = 0
    while i < numActors
        if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
            return
        endif
        Actor target = actors[i]
        if target != None && target != Caster && !target.IsDead()
            float tx = target.GetPositionX()
            float ty = target.GetPositionY()
            float tz = target.GetPositionZ() + 60.0

            ; --- Combined membership: (1) narrow pole always + (2) wedge if swinging ---
            float vx = tx - curOx
            float vy = ty - curOy
            float vz = tz - curOz
            float dist = Math.Sqrt(vx * vx + vy * vy + vz * vz)
            bool inCone = false
            bool viaPole = false   ; which detector caught them: pole stab = quiet (10), swing wedge = loud (100) (user 2026-07-04)
            float hitDot = 0.0
            float dgPerp = -1.0
            float dgEffR = -1.0
            if dist > 0.0001 && dist < beamRange
                float dotCur = vx * curDx + vy * curDy + vz * curDz

                ; === (1) POLE — test the WHOLE actor (ANY body part), not just feet+60 (user 2026-06-23) ===
                ; A tall creature (Frost Troll) stabbed in the torso/head was missed when only one low point
                ; (feet+60) was sampled against a 50u tube. Sample UP the actor's height (GetHeight) and widen
                ; the tube by a torso half-width (bodyR) so a stab catches any part. vx/vy are the (horizontal)
                ; offset — constant across height samples; only the Z term (svz) changes. Keeps the precise
                ; "point the tip at it" feel; the isStab Korose-mark gate below is UNCHANGED (intentional).
                float ah = target.GetHeight()
                if ah <= 0.0
                    ah = 128.0
                endif
                ; bodyR (extra tube width) REMOVED 2026-06-25 — still over-catching off-axis enemies (user:
                ; "hitting enemies further away from the blade"). Tube is now just the calibrated poleR floor.
                ; Add a small value back ONLY if big creatures start slipping the stab.
                float bodyR = 0.0
                float feetZ = target.GetPositionZ()
                ; 3 TORSO samples (0.3 / 0.5 / 0.7 of height) — was 4 across the FULL body (0.15..0.96). The
                ; head/feet extremes were the "more points hitting further away" the user saw; the torso is the
                ; main mass and still catches big creatures. (user 2026-06-25)
                int sp = 0
                while sp < 3 && !inCone
                    float svz = (feetZ + ah * (0.3 + (sp as float) * 0.2)) - curOz
                    float sdist = Math.Sqrt(vx * vx + vy * vy + svz * svz)
                    if sdist > 0.0001 && sdist < beamRange
                        float sdot = vx * curDx + vy * curDy + svz * curDz
                        if sdot > 0.0
                            ; MIDPOINT curve: full slope to the knee, then HALF-slope beyond (user 2026-06-26)
                            float spoleR = poleRadiusBase + sdist * poleSlope
                            if sdist > poleKneeDist
                                spoleR = (poleRadiusBase + poleKneeDist * poleSlope) + (sdist - poleKneeDist) * (poleSlope * 0.5)
                            endif
                            if spoleR < poleRadiusFloor
                                spoleR = poleRadiusFloor
                            elseif spoleR > poleRadiusCap
                                spoleR = poleRadiusCap
                            endif
                            spoleR = spoleR + bodyR
                            ; SQUARED perp test — skips the per-sample perpendicular Sqrt (the bulk of the cost,
                            ; spent on the samples that DON'T hit). sperpSq < spoleR^2 is the same test as
                            ; sperp < spoleR (both non-negative); a negative sperpSq (near-axis float noise)
                            ; reads as inCone, identical to the old perp=0 path. Behavior-identical. (perf 2026-06-23)
                            float sperpSq = sdist * sdist - sdot * sdot
                            if sperpSq < spoleR * spoleR
                                inCone = true
                                viaPole = true
                                hitDot = sdist
                                dgEffR = spoleR
                                if sperpSq > 0.0
                                    dgPerp = Math.Sqrt(sperpSq)   ; diag only (commented DTrace); 1 Sqrt, ONLY on a hit
                                endif
                            endif
                        endif
                    endif
                    sp += 1
                endwhile

                ; === (2) SWEPT WEDGE — only while swinging, and only if the pole missed ===
                ; The wide arc the blade swept since last tick; catches fast-swing targets
                ; the narrow pole's current-axis test rotated past between samples.
                if !inCone && haveWedge
                    float thick = dist * wedgeThickSlope
                    if thick < wedgeThickFloor
                        thick = wedgeThickFloor
                    elseif thick > wedgeThickCap
                        thick = wedgeThickCap
                    endif
                    ; off-plane distance must be within the wedge half-width
                    float outPlane = vx * nx + vy * ny + vz * nz
                    if outPlane < 0.0
                        outPlane = -outPlane
                    endif
                    if outPlane < thick
                        ; in-plane: is the target's direction inside the swept arc?
                        ; (n is perpendicular to both prev & cur, so v . prev/cur == in-plane . prev/cur)
                        float inPlaneSq = dist * dist - outPlane * outPlane
                        if inPlaneSq > 0.0001
                            float inPlaneLen = Math.Sqrt(inPlaneSq)
                            float cosPrev = (vx * wpx + vy * wpy + vz * wpz) / inPlaneLen
                            float cosCur = dotCur / inPlaneLen
                            ; Strict finite/endpoint handling through SafeAcos. Degenerate/NaN cos
                            ; defaults to 999deg so the in-arc test below fails (no false hit) instead of erroring.
                            float aPrev = 999.0
                            float aCur = 999.0
                            aPrev = SafeAcos(cosPrev, 999.0)
                            aCur = SafeAcos(cosCur, 999.0)
                            ; Inside the swept arc iff aPrev + aCur == swingAngle (great-circle
                            ; triangle inequality: equals swingAngle only on the true minor arc,
                            ; strictly exceeds everywhere else incl. the antipodal side).
                            ; +~5deg end forgiveness.
                            if aPrev + aCur <= swingAngle + 5.0
                                inCone = true
                                hitDot = dist
                                dgPerp = outPlane
                                dgEffR = thick
                            endif
                        endif
                    endif
                endif
            endif

            if inCone
                ; Per-target cooldown gate: marker present = skip. Capsule script
                ; shares the same cooldown bucket so boundary swings don't double-hit.
                if isStab && target.Is3DLoaded() && cachedKoroseMarkList != None && !cachedKoroseMarkList.HasForm(target)
                    if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
                        return
                    endif
                    cachedKoroseMarkList.AddForm(target)
                endif
                bool onCooldown = cachedHitCooldownMGEF != None && target.HasMagicEffect(cachedHitCooldownMGEF)
                if onCooldown
                    ; DTrace("[SHINSO PIERCE] cd_skip dot=" + (hitDot as int) + " target=" + target)
                elseif !target.Is3DLoaded()
                    ; CRASH GUARD — actor's 3D/physics not ready (just-spawned or
                    ; mid-teardown). Touching its Havok body => ACCESS_VIOLATION CTD.
                    ; DTrace("[SHINSO PIERCE] skip_not3dloaded dot=" + (hitDot as int) + " target=" + target)
                else
                    ; DTrace("[SHINSO PIERCE] hit dist=" + (hitDot as int) + " thick=" + (dgEffR as int) + " stab=" + isStab + " target=" + target)

                    ; === PIERCE SWING DAMAGE — tiered at the engine melee cap (~1500) ===
                    ; Inside engineZoneDist the engine's weapon-melee already damages on
                    ; contact, so the script's per-tick share is small (50) to avoid the
                    ; close-range double-up — but the first-tick STAB burst is kept. Beyond
                    ; engineZoneDist the script is the sole detector, so it deals full damage.
                    float dmg
                    if hitDot > engineZoneDist
                        if isStab
                            dmg = 600.0
                        else
                            dmg = 200.0
                        endif
                    else
                        if isStab
                            dmg = 400.0   ; impale burst kept at melee range (the deliberate first-tick spear)
                        else
                            ; Non-stab within melee range: the ENGINE deals the real damage, so the
                            ; script's per-tick share drops to ~0 (fires only for detection) — no double-dip.
                            dmg = 1.0
                        endif
                    endif
                    if !BladeScanCurrent(scanGeneration, scanSession, scanStamp)
                        return
                    endif
                    ; This hit is admitted. Complete its original response/cooldown even if
                    ; input changes while VM calls yield; cancel before admitting the next hit.
                    target.DamageActorValue("Health", dmg)

                    ; Confirm a hit on a living target, including one this damage kills.
                    ; UI output stays audible at range. This is not critical damage.
                    ; Bound crowd audio to one call per scan; engine cues remain independent.
                    if hitDot > engineZoneDist && !confirmedFarHit && BladeScanCurrent(scanGeneration, scanSession, scanStamp)
                        confirmedFarHit = true
                        if cachedBladeHitConfirm != None
                            cachedBladeHitConfirm.Play(Caster)
                        endif
                        if m_bladeScanNative && scanSession > 0 && BladeScanCurrent(scanGeneration, scanSession, scanStamp)
                            ShinsoNative.ProcessBladeHitRumble(scanSession, scanStamp)
                        endif
                    endif

                    if !target.IsDead()
                        float baseHP = target.GetBaseActorValue("Health")
                        bool isImmune = baseHP >= 1500.0 || target.GetLevel() >= 80

                        ; === TIER KNOCKBACK === non-immune AND within knockbackRange.
                        ; The range cap keeps the Havok impulse off far actors — both
                        ; pointless (invisible) and extra crash surface on spawned actors.
                        if !isImmune && hitDot < knockbackRange
                            float ratio = target.GetLevel() as float / playerLevel as float
                            bool isWeak   = ratio < 0.5
                            bool isStrong = ratio >= 0.8
                            ; isWeak forces isBlocking false anyway — skip the call entirely
                            ; (predator NPCs lack the IsBlocking anim var and log a noise error otherwise)
                            bool isBlocking = false
                            if !isWeak && m_actorTypeAnimal != None && !target.GetRace().HasKeyword(m_actorTypeAnimal)
                                isBlocking = target.GetAnimationVariableBool("IsBlocking")
                            endif

                            if isWeak
                                Caster.PushActorAway(target, 5.0)
                            elseif !isStrong
                                if !isBlocking
                                    Caster.PushActorAway(target, 3.0)
                                else
                                    Caster.PushActorAway(target, 1.5)
                                endif
                            else
                                if !isBlocking
                                    Caster.PushActorAway(target, 1.1)
                                endif
                            endif
                        endif

                        ; === VANILLA-ALIGNED BLEED (once per 5s per target, like Bleeding Strikes) ===
                        if cachedBleedSpell != None && cachedBleedMGEF != None && !target.HasMagicEffect(cachedBleedMGEF)
                            cachedBleedSpell.Cast(Caster, target)
                        endif

                        ; === First-engagement combat setup (one-time) ===
                        ; Re-check IsDead — bleed cast above + concurrent scripts can finish the
                        ; target between the gate above and here, leaving StartCombat on a corpse.
                        if !target.IsDead() && !target.IsInCombat()
                            ; Detection level 0-100 (3 was a whisper -> foes aggroed BLIND and wandered searching).
                            ; Pole stab = 10 (a precise pierce can stay near-stealthy); swing = 100 (unmissable). (user 2026-07-04)
                            int _noiseLvl = 100
                            if viaPole
                                _noiseLvl = 10
                            endif
                            Caster.CreateDetectionEvent(Caster, _noiseLvl)
                            target.SendAssaultAlarm()   ; register a real CRIME (bounty + witnesses), not just aggro
                            if !Caster.IsDead() && !target.IsDead()
                                target.StartCombat(Caster)
                            endif
                            target.EvaluatePackage()
                        endif

                        ; === STAMP COOLDOWN MARKER on target (shared bucket with capsule script) ===
                        if cachedHitCooldownSpell != None
                            cachedHitCooldownSpell.Cast(Caster, target)
                        endif

                        ; Retain existing far-hit blood. Audio confirmation was issued above.
                        ; engineZoneDist is a policy threshold, not a proven collision limit.
                        if hitDot > engineZoneDist
                            if cachedBloodIPDS != None && BladeScanCurrent(scanGeneration, scanSession, scanStamp)
                                if m_bladeBloodNative
                                    bloodTarget[0] = target
                                    bloodNodeIdx = ShinsoNative.ProcessButoBlood(bloodTarget, cachedBloodIPDS, None, None, 0.0, bloodNodeIdx)
                                else
                                    target.PlayImpactEffect(cachedBloodIPDS, ButoBloodNode(bloodNodeIdx), Utility.RandomFloat(-1.0, 1.0), Utility.RandomFloat(-1.0, 1.0), -0.3, 96.0, false, false)
                                    bloodNodeIdx += 1
                                endif
                            endif
                        endif

                        ; === STAB STAGGER === Forced stagger on the first scan tick after each
                        ; extend. Applies regardless of HP/level immunity (target's stagger-resist
                        ; perk is the only gate — matches vanilla Impact perk's reach).
                        if isStab && cachedBankaiStaggerSpell != None
                            cachedBankaiStaggerSpell.Cast(Caster, target)
                        endif
                    endif
                endif
            endif

            ; ============ TEMP DIAGNOSTICS — per-enemy (remove after tuning) ============
            ; Nearby enemies: off-wedge distance (perp) vs the pole half-width (effR)
            ; at that range, and whether the hit landed.
            if dgEffR >= 0.0 && dist < 12000.0
                ; DTrace("[SHINSO DIAG] e dist=" + (dist as int) + " perp=" + (dgPerp as int) + " effR=" + (dgEffR as int) + " hit=" + inCone)
            endif
            ; ============ END DIAGNOSTICS ============
        endif
        i += 1
    endwhile
    lodPass += 1
    endwhile
EndFunction

; Retired ambient entry points retained for saved-script compatibility. No new emitters/audio.
Function PrepareButoAmbientSlash(Actor Caster)
    ; Disabled by user request; StopButoAmbientSlash retains legacy cleanup.
    StopButoAmbientSlash()
EndFunction

Function StartButoAmbientSlash(Actor Caster, float hx, float hy, float hz, float fdx, float fdy, float fdz)
    ; Disabled by user request; StopButoAmbientSlash retains legacy cleanup.
    return
EndFunction

Function StartButoAmbientEmitter(ObjectReference emitter, float x, float y, float z, int generation, bool nearSource)
    ; Disabled by user request; StopButoAmbientSlash retains legacy cleanup.
    return
EndFunction

Function StopButoAmbientSlash()
    m_butoAmbientGeneration += 1
    int nearID = m_butoSlashNearID
    int farID = m_butoSlashFarID
    ObjectReference nearRef = m_butoSlashNearRef
    ObjectReference farRef = m_butoSlashFarRef
    m_butoSlashNearID = -1
    m_butoSlashFarID = -1
    m_butoSlashNearRef = None
    m_butoSlashFarRef = None
    if nearID > 0
        Sound.StopInstance(nearID)
    endif
    if farID > 0
        Sound.StopInstance(farID)
    endif
    if nearRef != None
        nearRef.Disable()
        nearRef.Delete()
    endif
    if farRef != None
        farRef.Disable()
        farRef.Delete()
    endif
    if nearID > 0 || farID > 0 || nearRef != None || farRef != None
        DTrace("[ShinsoButoAmbient] stop generation=" + m_butoAmbientGeneration + " near=" + nearID + " far=" + farID)
    endif
EndFunction
