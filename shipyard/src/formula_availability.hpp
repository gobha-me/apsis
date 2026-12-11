#pragma once

#include "internal.hpp"

#include <limits>
#include <set>

namespace apsis::shipyard::detail {
struct FormulaRange {
    double low = -std::numeric_limits<double>::infinity();
    double high = std::numeric_limits<double>::infinity();
};

using FormulaRanges = std::map<std::string, FormulaRange, std::less<>>;

struct FormulaAvailability {
    std::set<std::string, std::less<>> dependent_faults;
    std::vector<Issue> independent_faults;
};

// Check whether changing an unavailable input within its bounds could remove
// an arithmetic fault. Bounds only classify failures; they supply no values
// to the concrete evaluator or any reported metric.
FormulaAvailability formula_availability(const Json& formula, const Json& variables,
                                         const FormulaRanges& ranges, const std::string& path,
                                         const std::vector<Issue>& concrete_faults);
} // namespace apsis::shipyard::detail
