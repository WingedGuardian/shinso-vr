Scriptname ShinsoNative Hidden Native

; API version 4. Guard any native with SKSE.GetPluginVersion("ShinsoNative") >= 1.
int Function GetVersion() global native

; Requests native knockback once per eligible target; returns requests issued.
; The engine may defer requests. A count is not confirmation of visible motion.
; Never retry/replay a batch automatically after this call.
int Function PushBatch(ObjectReference akSource, Actor[] akTargets, float afForce) global native

; -1 means PLANCK interface unavailable before effects. Otherwise returns calls made.
; Caller owns exclusion lifetime. Do not replay a zero/partial result.
int Function IgnoreBatch(Actor[] akTargets, bool abIgnore) global native

; v3 registry: memory only. Prefer the Process aliases for Wake/Alarm below.
; RegisterNearby: -2 while a pending registration is younger than 3 seconds.
; IgnoreRegistered(true): -2 when already applied. Missing PLANCK: -1.
int Function RegisterNearby(ObjectReference akSource, float afRadius) global native
int Function RegisterTargets(Actor[] akTargets) global native
int Function IgnoreRegistered(bool abIgnore) global native
int Function WakeRegistered() global native
int Function ReleaseRegistered(ObjectReference akSource, float afForce, bool abPush) global native
int Function AlarmRegistered(ObjectReference akSource) global native

; One caller-paced 10 Hz Buto pulse; pass abKnock=true each combat pulse.
; Damage = 450 * min(dt, 0.15); force starts at 4. No native tick or slow.
; At end/cancel send a valid zero-range pulse (unit aim, damage 0, abKnock=false).
; Zero range clears owned block cues/knock state, even with akCaster=None.
; It preserves the lethal queue: Take/drain it separately; discard on cancellation.
; Lethals receive only Korose marking and are returned by ProcessButoTakeLethal.
Actor[] Function ProcessButoPulse(Actor akCaster, float afOx, float afOy, float afOz, float afDx, float afDy, float afDz, float afRange, float afHalfWidth, float afDamage, float afKnockForce, bool abKnock, FormList akKoroseList, int aiBloodCap) global native
Actor[] Function ProcessButoTakeLethal() global native

; Prefer these synced spellings on Papyrus Tweaks. Old bindings remain aliases.
int Function ProcessAlarmRegistered(ObjectReference akSource) global native
int Function ProcessWakeRegistered() global native

; v4.1: guard this new function with SKSE.GetPluginVersion("ShinsoNative") >= 6.
; GetVersion intentionally stays 4; metadata version is 4.1.0.0.
; Next index is normalized to 0..4 and advances per live/loaded array entry.
int Function ProcessButoBlood(Actor[] akTargets, ImpactDataSet akImpact, Sound akSlash, VisualEffect akSpray, float afSprayDuration, int aiNodeIndex) global native

; v4.2: requires SKSE.GetPluginVersion("ShinsoNative") >= 7. GetVersion stays 4.
Actor[] Function ProcessButoPulseOwed(Actor akCaster, float afOx, float afOy, float afOz, float afDx, float afDy, float afDz, float afRange, float afHalfWidth, float afDPS, float afMaxChargeSec, float afKnockForce, bool abKnock, FormList akKoroseList, int aiBloodCap) global native

; v4.3: guard with SKSE.GetPluginVersion("ShinsoNative") >= 8. GetVersion stays4.
; False returns lethals for full Papyrus death; true returns completed native deaths for Papyrus impulse only.
Actor[] Function ProcessButoTick(Actor akCaster, float afOx, float afOy, float afOz, float afDx, float afDy, float afDz, float afRange, float afHalfWidth, float afDPS, float afMaxChargeSec, float afKnockForce, bool abKnock, FormList akKoroseList, int aiBloodCap, ImpactDataSet akImpact, Sound akSlash, VisualEffect akSpray, float afSprayDuration, bool abDetect, bool abNativeDeath = false) global native

; Phase1 blade swap: gate on SKSE PluginInfo >= 10. Effects remain Papyrus.
int Function ProcessBladeBegin(Actor owner, Weapon baseBlade, Weapon longBlade, float debounceSec = 0.25) global native
bool Function ProcessBladeSuspend(int session, bool suspend) global native
int Function ProcessBladeState(int session) global native
bool Function ProcessBladeEnd(int session) global native

; Positive receipt: queued once, never replay via RemoteCast afterward. Negative: no delivery accepted.
int Function ProcessShikaiCast(Actor akOwner, Spell akManagedSpell, ObjectReference akSource, float ax, float ay, float az, float adx, float ady, float adz) global native

; PluginInfo >= 17. Getter reads owned state only; 0 means invalid/inactive.
int Function GetBladeScanStamp(int session) global native
bool Function ProcessBladeHitRumble(int session, int stamp) global native

; PluginInfo >=19. Cached per-activation INI baseline; no runtime settings capture.
int Function ProcessBladeBeginPlanck(Actor owner, Weapon baseBlade, Weapon longBlade, float swing, float stab, float hand, float debounceSec = 0.25) global native
