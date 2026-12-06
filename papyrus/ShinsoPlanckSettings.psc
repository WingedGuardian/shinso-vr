Scriptname ShinsoPlanckSettings Hidden

; Required reader: Papyrus Ini Manipulator. Never sample another mod's live override.
float[] Function ReadBaseline(string iniPath = "Data/SKSE/Plugins/activeragdoll.ini") Global
    float[] values = new float[3]
    values[0] = -1.0
    values[1] = -1.0
    values[2] = -1.0
    if !MiscUtil.FileExists("Data/SKSE/Plugins/PapyrusIniManipulator.dll") || !MiscUtil.FileExists(iniPath)
        return values
    endif
    if PapyrusIniManipulator.GetVersion() == ""
        return values
    endif
    values[0] = PapyrusIniManipulator.PullFloatFromIni(iniPath, "Settings", "hitSwingSpeedThreshold", 5.0)
    values[1] = PapyrusIniManipulator.PullFloatFromIni(iniPath, "Settings", "hitStabSpeedThreshold", 2.0)
    values[2] = PapyrusIniManipulator.PullFloatFromIni(iniPath, "Settings", "hitRequiredHandSpeedRoomspace", 1.0)
    if !ValidBaseline(values)
        values[0] = -1.0
        values[1] = -1.0
        values[2] = -1.0
    endif
    return values
EndFunction

bool Function ValidBaseline(float[] values) Global
    if !values || values.Length != 3
        return false
    endif
    return ValidThresholds(values[0], values[1], values[2])
EndFunction

bool Function ValidThresholds(float swing, float stab, float hand) Global
    float finite = (swing - swing) + (stab - stab) + (hand - hand)
    return finite > -1.0 && finite < 1.0 && swing >= 0.0 && stab >= 0.0 && hand >= 0.0
EndFunction

; Read current values only to avoid redundant writes, never as the release baseline.
bool Function ApplyGate(bool openGate, float[] baseline) Global
    if !ValidBaseline(baseline)
        return false
    endif
    float swing = PLANCK.GetSetting("hitSwingSpeedThreshold")
    float stab = PLANCK.GetSetting("hitStabSpeedThreshold")
    float hand = PLANCK.GetSetting("hitRequiredHandSpeedRoomspace")
    if !ValidThresholds(swing, stab, hand)
        return false
    endif
    float desiredSwing = baseline[0]
    float desiredStab = baseline[1]
    float desiredHand = baseline[2]
    if openGate
        desiredSwing = 0.0
        desiredStab = 0.0
        desiredHand = 0.0
    endif
    bool swingOK = true
    bool stabOK = true
    bool handOK = true
    if swing != desiredSwing
        swingOK = PLANCK.SetSetting("hitSwingSpeedThreshold", desiredSwing)
    endif
    if stab != desiredStab
        stabOK = PLANCK.SetSetting("hitStabSpeedThreshold", desiredStab)
    endif
    if hand != desiredHand
        handOK = PLANCK.SetSetting("hitRequiredHandSpeedRoomspace", desiredHand)
    endif
    return swingOK && stabOK && handOK
EndFunction
