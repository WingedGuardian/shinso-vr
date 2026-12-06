Scriptname ShinsoDamageMarkerScript extends ObjectReference

Event OnLoad()
    RegisterForSingleUpdate(5.0)
EndEvent

Event OnUpdate()
    Disable()
    Delete()
EndEvent
