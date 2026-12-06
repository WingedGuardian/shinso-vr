#include "../src/planck_protocol.hpp"
#include <array>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
int checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
struct Actor { bool dead = false, loaded = true; };
struct API {
    std::set<Actor*> ignored;
    int adds = 0, removes = 0;
    void AddIgnoredActor(Actor* a) { ignored.insert(a); ++adds; }
    void RemoveIgnoredActor(Actor* a) { ignored.erase(a); ++removes; }
};
API* response = nullptr;
std::vector<unsigned int> revisions;
void* getAPI(unsigned int revision) {
    revisions.push_back(revision);
    return revision == 1 ? response : nullptr;
}
struct Messaging {
    bool dispatchOK = true, provideFunction = true;
    mutable int calls = 0;
    bool Dispatch(std::uint32_t type, void* data, std::uint32_t bytes, const char* receiver) const {
        ++calls;
        check(type == 0x92F38745, "wrong protocol ID");
        check(bytes == sizeof(void*), "wrong message layout/length");
        check(std::string_view(receiver) == "PLANCK", "receiver must be SKSE name, not DLL filename");
        auto* packet = static_cast<shinso::PlanckMessage*>(data);
        check(!packet->GetApiFunction, "message pointer not initialized");
        if (dispatchOK && provideFunction) packet->GetApiFunction = getAPI;
        return dispatchOK;
    }
};
}
int main() {
    try {
        check(shinso::requestPlanck<API>(static_cast<Messaging*>(nullptr)) == nullptr, "missing messaging admitted");
        Messaging messages;
        messages.dispatchOK = false;
        check(!shinso::requestPlanck<API>(&messages), "failed dispatch admitted");
        check(revisions.empty(), "failed dispatch requested API");
        messages.dispatchOK = true; messages.provideFunction = false;
        check(!shinso::requestPlanck<API>(&messages), "missing provider admitted");
        check(revisions.empty(), "missing provider requested API");
        messages.provideFunction = true;
        check(!shinso::requestPlanck<API>(&messages), "null interface admitted");
        API api; response = &api;
        check(shinso::requestPlanck<API>(&messages) == &api, "valid interface lost");
        check(revisions == std::vector<unsigned int>{1, 1}, "revision other than 1 requested");

        Actor self, a, b;
        std::array<Actor*, 6> actors{nullptr, &self, &a, &a, &b, &b};
        std::vector<shinso::Reason> reasons;
        auto operation = [](API& targetAPI, Actor* actor, bool ignore, std::size_t) {
            if (ignore) targetAPI.AddIgnoredActor(actor);
            else targetAPI.RemoveIgnoredActor(actor);
        };
        auto record = [&](std::size_t, shinso::Reason reason, std::int32_t) { reasons.push_back(reason); };
        auto n = shinso::issueIgnoreBatch<API, Actor>(nullptr, &self, actors, true, operation, record);
        check(n == -1 && api.adds == 0 && reasons.empty(), "unavailable add had side effects");
        n = shinso::issueIgnoreBatch<API, Actor>(nullptr, &self, actors, false, operation, record);
        check(n == -1 && api.removes == 0 && reasons.empty(), "unavailable remove had side effects");
        n = shinso::issueIgnoreBatch<API, Actor>(&api, &self, actors, true, operation, record);
        check(n == 2 && api.adds == 2 && api.ignored.size() == 2, "add counts or dedup wrong");
        check(!api.ignored.contains(&self) && !api.ignored.contains(nullptr), "player/None excluded");
        check(reasons == std::vector<shinso::Reason>{shinso::Reason::none, shinso::Reason::source,
            shinso::Reason::dispatched, shinso::Reason::duplicate, shinso::Reason::dispatched,
            shinso::Reason::duplicate}, "ignore skip accounting wrong");
        // Cleanup must still erase original actor pointers after death/unload.
        a.dead = true; a.loaded = false; b.loaded = false;
        n = shinso::issueIgnoreBatch<API, Actor>(&api, &self, actors, false, operation, record);
        check(n == 2 && api.removes == 2 && api.ignored.empty(), "cleanup filtered dead/unloaded actors");
        // Count means API calls, not newly changed membership (same as author wrappers).
        n = shinso::issueIgnoreBatch<API, Actor>(&api, &self, actors, false, operation, record);
        check(n == 2 && api.removes == 4 && api.ignored.empty(), "idempotent erase misreported");
        std::span<Actor* const> empty;
        check(shinso::issueIgnoreBatch<API, Actor>(&api, &self, empty, true, operation, record) == 0, "empty batch failed");
        Actor unvisited;
        std::array<Actor*, 3> faulted{&a, &b, &unvisited};
        int attempts = 0, prefix = 0;
        try {
            shinso::issueIgnoreBatch<API, Actor>(&api, &self, faulted, true,
                [&](API& targetAPI, Actor* actor, bool ignore, std::size_t i) {
                    if (++attempts == 2) throw std::runtime_error("injected API failure");
                    operation(targetAPI, actor, ignore, i);
                }, [&](std::size_t, shinso::Reason, std::int32_t count) { prefix = count; });
        } catch (const std::runtime_error&) {}
        check(attempts == 2 && prefix == 1 && api.ignored.contains(&a) && !api.ignored.contains(&unvisited),
            "partial failure replayed or lost its completed prefix");
        std::cout << checks << " PLANCK protocol/ignore checks passed (mock interface; no game calls)\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
