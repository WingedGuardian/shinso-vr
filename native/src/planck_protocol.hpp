#pragma once
#include "batch.hpp"
#include <type_traits>

namespace shinso {
// The SKSE receiver is PluginInfo.name, not the activeragdoll.dll filename.
inline constexpr char planckReceiver[] = "PLANCK";
struct PlanckMessage {
    enum : std::uint32_t { kMessage_GetInterface = 0x92F38745 };
    void* (*GetApiFunction)(unsigned int revisionNumber) = nullptr;
};
static_assert(sizeof(PlanckMessage) == sizeof(void*));
static_assert(std::is_standard_layout_v<PlanckMessage>);

template<class Interface, class Messaging>
Interface* requestPlanck(const Messaging* messaging) {
    if (!messaging) return nullptr;
    PlanckMessage packet;
    if (!messaging->Dispatch(PlanckMessage::kMessage_GetInterface, &packet,
                            static_cast<std::uint32_t>(sizeof(packet)), planckReceiver) ||
        !packet.GetApiFunction) return nullptr;
    return static_cast<Interface*>(packet.GetApiFunction(1));
}

template<class Interface, class Actor, class Operation, class Record>
std::int32_t issueIgnoreBatch(Interface* api, Actor* self, std::span<Actor* const> targets,
                             bool ignore, Operation operation, Record record) {
    if (!api) return -1; // Unavailable is the sole pre-effect fallback verdict.
    return issueBatch<Actor, Actor>(self, targets,
        [&](Actor* actor, std::size_t i) {
            operation(*api, actor, ignore, i);
            return Reason::dispatched;
        }, record);
}
} // namespace shinso
