#include "../src/batch.hpp"
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
int checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
struct Source {};
struct Actor : Source { shinso::Reason result = shinso::Reason::dispatched; };
}
int main() {
    try {
        for (float force : {0.f, -1.f, std::numeric_limits<float>::infinity(),
                            -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
            check(!shinso::validForce(force), "invalid force admitted");
        check(shinso::validForce(25.f), "normal force rejected");
        check(shinso::validOrigin(1.f, 2.f, 3.f), "finite origin rejected");
        const float bad = std::numeric_limits<float>::quiet_NaN();
        check(!shinso::validOrigin(bad, 2.f, 3.f), "invalid x admitted");
        check(!shinso::validOrigin(1.f, bad, 3.f), "invalid y admitted");
        check(!shinso::validOrigin(1.f, 2.f, bad), "invalid z admitted");

        Actor source, good, dead, unloaded, low, noProcess;
        dead.result = shinso::Reason::dead; unloaded.result = shinso::Reason::unloaded;
        low.result = shinso::Reason::nonHigh; noProcess.result = shinso::Reason::noProcess;
        std::array<Actor*, 8> input{nullptr, &source, &good, &good, &dead, &unloaded, &low, &noProcess};
        std::vector<shinso::Reason> reasons;
        int calls = 0;
        auto issued = shinso::issueBatch<Actor, Source>(&source, input,
            [&](Actor* a, std::size_t) { ++calls; return a->result; },
            [&](std::size_t, shinso::Reason reason, std::int32_t) { reasons.push_back(reason); });
        check(issued == 1, "count includes skipped targets");
        check(calls == 5, "None/source/duplicate reached dispatch");
        check(reasons == std::vector<shinso::Reason>{shinso::Reason::none, shinso::Reason::source,
              shinso::Reason::dispatched, shinso::Reason::duplicate, shinso::Reason::dead,
              shinso::Reason::unloaded, shinso::Reason::nonHigh, shinso::Reason::noProcess}, "skip accounting differs");

        for (std::size_t count : {std::size_t{0}, std::size_t{8}, std::size_t{24}, std::size_t{128}}) {
            std::vector<Actor> actors(count);
            std::vector<Actor*> targets;
            for (auto& a : actors) targets.push_back(&a);
            std::size_t observed = 0;
            const auto total = shinso::issueBatch<Actor, Source>(&source, targets,
                [](Actor*, std::size_t) { return shinso::Reason::dispatched; },
                [&](std::size_t i, shinso::Reason, std::int32_t prefix) {
                    check(i == observed++, "batch order changed");
                    check(prefix == static_cast<std::int32_t>(i + 1), "prefix not exact");
                });
            check(total == static_cast<std::int32_t>(count), "array count truncated");
            check(observed == count, "array not fully visited");
        }
        std::array<Actor*, 2> interrupted{&good, &dead};
        int attempts = 0, completedPrefix = 0;
        try {
            shinso::issueBatch<Actor, Source>(&source, interrupted,
                [&](Actor*, std::size_t) {
                    if (++attempts == 2) throw std::runtime_error("injected dispatch fault");
                    return shinso::Reason::dispatched;
                }, [&](std::size_t, shinso::Reason, std::int32_t n) { completedPrefix = n; });
        } catch (const std::runtime_error&) {}
        check(attempts == 2 && completedPrefix == 1, "failure retried or lost completed prefix");
        std::cout << checks << " pushbatch contract checks passed (offline; no game calls)\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
