Scriptname ShinsoPowerTrigger extends ActiveMagicEffect
{Thin trigger for the Bankai-only techniques (Korose / Buto: Renjin).
 When its host LesserPower is cast, it flips a request GlobalVariable to 1.
 The running Bankai proto-script's OnUpdate detects the flag, runs the
 technique, and clears it. One script serves both triggers — each MGEF
 instance points RequestFlag at its own global (KoroseRequested / ButoRequested).}

GlobalVariable Property RequestFlag auto

Event OnEffectStart(Actor akTarget, Actor akCaster)
    if RequestFlag != None
        RequestFlag.SetValue(1.0)
    endif
EndEvent
