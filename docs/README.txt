SHINSO — KAMISHINI NO YARI  (Gin Ichimaru's Zanpakuto for Skyrim VR)
Version 2.1

Shikai, Bankai, Butō Renjin and Korose for Skyrim VR, with a Judgement Cut End
opening for Bankai's release.

------------------------------------------------------------------------
REQUIREMENTS (install these first, VR versions)
------------------------------------------------------------------------
  - SKSE VR
  - VR Address Library for SKSEVR
  - Papyrus Extender VR (powerofthree)
  - PLANCK 0.8.0 or newer
  - HIGGS
  - VRIK Player Avatar
  - PapyrusUtil (the VR file)                  new in 2.0
  - Papyrus Ini Manipulator                    new in 2.0 (Bankai won't start without it)
  - Judgement Cut End - ap05's Remake, WingedGuardian's VR port
    ("Judgement Cut End - ap05's Remake.esp"). The flat-screen JCE does not work in VR.

The ShinsoNative SKSE plugin (SKSE/Plugins/ShinsoNative.dll) is included.
It needs Skyrim VR 1.4.15 with SKSE VR 2.0.12 (runtime 1.4.15.1).

------------------------------------------------------------------------
INSTALL
------------------------------------------------------------------------
Install with your mod manager, or extract into Data/. Enable ShinsoJCE.esp
after its masters. When asked about overwrites, let Shinso win: it replaces
five Judgement Cut End scripts (zzz_ap05sFXsc, zzz_ap05sFXsc3, zzz_ap05sFXsc4,
zzz_ap05sFXsc_Spelldmg, zzz_ap05sFXsc_Timestop). Those replacements also
affect standalone JCE while Shinso is installed. To go back to JCE alone,
uninstall Shinso and restore the JCE port's original scripts.

UPDATING FROM 2.0
  End Bankai, save, and exit Skyrim VR. Install 2.1 over 2.0, letting it
  overwrite, then restart. Your save is fine. The 2.0 Bankai timer files
  still work with 2.1.

UPDATING FROM 1.0
  1. End Bankai, save, and exit Skyrim VR.
  2. Remove 1.0 (and any 1.0 Bankai timer file), install 2.1, restart.
  Your save is fine; no reset is needed. Do not use the 1.0 timer files
  with 2.1: they replace the plugin and Bankai script with 1.0 versions.

------------------------------------------------------------------------
BANKAI DURATION
------------------------------------------------------------------------
The main download is the 5-minute Bankai. For a 10-minute or unlimited
Bankai, install the matching optional file (the 2.0 timer files work with 2.1)
after the main file and let
it overwrite ShinsoJCE.esp and Scripts/ShinsoBankaiProtoScript.pex. Switch
only while Bankai is not active, then fully restart the game.

------------------------------------------------------------------------
USE
------------------------------------------------------------------------
The sealed sword is added to your inventory at level 2. Powers unlock as you
level: Shikai 15, Bankai 30, Butō Renjin 40, Korose 50. Select a power and use
your power/shout button. Bankai can be used once per in-game day. While
Bankai is active, hold the right trigger to extend the blade and release it
to retract. Butō Renjin and Korose are Bankai techniques.

------------------------------------------------------------------------
COMPATIBILITY
------------------------------------------------------------------------
Physical Collision VR: optional. Add the two Extended blade names to its
exclusions; see PCVR-COMPATIBILITY.txt.

Immersive Weapon Penetration VR: keep IWP's stab effort at 100%. Lower
settings change the same PLANCK hit thresholds Shinso opens and restores.

HIGGS: while the Bankai blade is extended, Shinso lowers HIGGS's
weapon-collision delay to 0.1 seconds (HIGGS's own default, never above your
setting) so the blade connects at once, and restores your value when it
retracts. This needs HIGGS 1.10.4 or newer; with an older HIGGS the blade
works with HIGGS's normal delay.

PLANCK: Shinso reads three melee thresholds from activeragdoll.ini once per
Bankai, sets them to zero while the blade is extended, and restores them on
retract. Another mod changing those same live settings can conflict. With a
PLANCK older than 0.8.0 the blade still works, using a slower script path.

------------------------------------------------------------------------
AUDIO / VOICES
------------------------------------------------------------------------
Sound effects ship with generic Skyrim-derived defaults; Gin's voice lines
are silent. No BLEACH audio is included.

If you own BLEACH: Rebirth of Souls, the optional "Shinso Bleach Audio
Installer" extracts Gin's real voice and sound effects from your own copy of
the game and installs them for you.

Or bring your own: drop Skyrim .xwm files as loose files at these paths
(a loose file overrides the packaged default):

    Data\Sound\FX\Shinso\
        bankai_on_voice.xwm   shikai_voice.xwm    shikai_voice2.xwm
        buto_voice.xwm        korose_voice.xwm    ksny_voice.xwm     (voices)
        blade_extend.xwm      blade_retract.xwm   bankai_off.xwm
        shikai_cast.xwm       bankai_on_sfx2.xwm  buto_renjin.xwm    (effects)
        blade_hum.xwm         (looping hum while the Bankai blade is extended;
                               silent by default)

------------------------------------------------------------------------
DIAGNOSTICS
------------------------------------------------------------------------
SKSE/Plugins/ShinsoNative.ini: bDiagnosticLogging = 0 by default. Set it to 1
and restart for detailed timing and target logs when reporting a problem.
The log (Documents/My Games/Skyrim VR/SKSE/ShinsoNative.log) starts fresh
each launch.

If an older save is missing a power you have already earned, open the
console outside Bankai and run:
    cqf ShinsoQuest CheckPowerUnlocks

------------------------------------------------------------------------
KNOWN LIMITS
------------------------------------------------------------------------
  - Without ShinsoNative (or on an unsupported game version) the mod falls
    back to slower script-only paths with fewer features.
  - Beyond about 1500 units the extended blade's hits are detected by
    script, and very fast swings at long range can occasionally miss.
  - Bankai's release flings everyone caught in the time-stop, followers
    included, and the blade can hit people you can't see.

------------------------------------------------------------------------
SOURCE AND CREDITS
------------------------------------------------------------------------
ShinsoNative is GPL-3.0. Its license and third-party notices are next to the
DLL in SKSE/Plugins, and its full source is a separate download on the Nexus
page (ShinsoNative-6.8-Source-GPL.zip). Papyrus
sources are in Scripts/Source. See CHANGELOG.txt and CREDITS.txt.
