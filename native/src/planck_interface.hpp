// Revision-1 ABI adapted from the author headers; see binding-source-manifest.json.
#pragma once
#include <SKSE/Impl/PCH.h>
#include <RE/Skyrim.h>

namespace shinso::api::planck {

    struct PlanckHitData
    {

        RE::NiPoint3 position;

        RE::NiPoint3 velocity;

        RE::NiPointer<RE::NiAVObject> node = nullptr;

        RE::BSFixedString nodeName = nullptr;

        bool isLeft;
    };

    struct PlanckHitEvent : RE::TESHitEvent
    {

        void *hitData;

        PlanckHitData extendedHitData;
    };

    constexpr std::uint32_t hitEventMagicNumber = 0x59914000;

    struct IPlanckInterface001
    {

        virtual unsigned int GetBuildNumber() = 0;

        virtual bool Deprecated1(const std::string_view &name, double &out) = 0;
        virtual bool Deprecated2(const std::string &name, double val) = 0;

        virtual void AddIgnoredActor(RE::Actor *actor) = 0;
        virtual void RemoveIgnoredActor(RE::Actor *actor) = 0;

        virtual void AddAggressionIgnoredActor(RE::Actor *actor) = 0;
        virtual void RemoveAggressionIgnoredActor(RE::Actor *actor) = 0;

        virtual void SetAggressionLowTopic(RE::Actor *actor, RE::TESTopic *topic) = 0;

        virtual void SetAggressionHighTopic(RE::Actor *actor, RE::TESTopic *topic) = 0;

        virtual void AddRagdollCollisionIgnoredActor(RE::Actor *actor) = 0;
        virtual void RemoveRagdollCollisionIgnoredActor(RE::Actor *actor) = 0;

        virtual PlanckHitData GetLastHitData() = 0;

        virtual RE::TESHitEvent *GetCurrentHitEvent() = 0;

        virtual bool GetSettingDouble(const char *name, double &out) = 0;
        virtual bool SetSettingDouble(const char *name, double val) = 0;
    };
}
