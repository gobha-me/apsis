#pragma once

#include <apsis/shipyard/loader.hpp>

namespace apsis::shipyard::detail {
bool has_jump_fuel(double charges, const RulesSnapshot& rules);
// The definition must have been imported with the active snapshot.
// Load overrides have already passed the same normalization/input checks.
Result<Json> calculate_performance(const Json& definition,
                                   const RulesSnapshot& rules,
                                   const SchemaSet& schemas,
                                   const Json& loads);
} // namespace apsis::shipyard::detail
