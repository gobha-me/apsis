#pragma once

#include "pilot/bots.hpp"

namespace apsis::spike {

inline constexpr uint32_t kReferenceSeed = 333860;
inline constexpr int kDaysPerYear = 360;

inline world::World start_pilot(uint32_t seed) {
    auto state = world::create(seed, 4, Rules{});
    while (state.day < 25 * kDaysPerYear) {
        world::step(state);
    }
    world::submit(state, Action{world::A_START, {0}});
    world::tick(state);
    return state;
}

inline void run_pilot_year(world::World& state) {
    for (int day = 0; day < kDaysPerYear; ++day) {
        if (world::ready(state)) {
            for (const auto& action : world::decideBot(state, world::S_HAULER)) {
                world::submit(state, action);
            }
        }
        world::tick(state);
    }
}

inline std::string state_digest(const world::World& state) {
    return hashBytes(world::checkpoint(state));
}

} // namespace apsis::spike
