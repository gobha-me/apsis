#pragma once

#include <apsis/shipyard/loader.hpp>

namespace apsis::shipyard {
// Unspecified fractions retain the normalized blueprint's current loads.
// Overrides affect this design; carried craft retain their own current loads.
struct LoadFractions {
    std::optional<double> cargo = std::nullopt;
    std::optional<double> jumpFuel = std::nullopt;
    std::optional<double> sublightFuel = std::nullopt;
};

enum class BlankType { ship, station };
// An empty blueprint using active defaults and the minimum deck count. This
// authoring source does not imply structural approval or assign F20 values.
// Generated deck names use the active deckName and their one-based level.
// Throws std::length_error if a level exceeds the active name limit, there are
// more than 4,096 decks, or the canonical blueprint exceeds the default byte limit.
Json blank_blueprint(const RulesSnapshot& rules, BlankType type = BlankType::ship);

// DESIGN.md result envelope, including a freshly normalized definition and
// current/empty/half/full performance. Imported caches are never authoritative.
Json perf(std::string_view bytes, const RulesSnapshot& rules,
          const SchemaSet& schemas, LoadFractions loads = {},
          InputLimits limits = {});
} // namespace apsis::shipyard
