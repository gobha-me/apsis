#pragma once

#include <apsis/shipyard/loader.hpp>
#include <cstdint>

namespace apsis::shipyard {
inline constexpr std::uint32_t station_generator_version = 1;

// Builds a station from the seed, generator version, and active rules.
// Returns an apsis-shipyard-result-v1 build envelope. The ordinary validator
// fills data.definition and diagnostics once a layout can be constructed.
Json generate_station(std::uint64_t seed, std::uint32_t version,
                      const RulesSnapshot& rules, const SchemaSet& schemas,
                      InputLimits limits = {});
} // namespace apsis::shipyard
