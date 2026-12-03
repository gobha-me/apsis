#pragma once
#include <apsis/shipyard/loader.hpp>
#include <utility>
namespace apsis::shipyard::detail {
inline constexpr std::size_t maxIssues = 128;
// Stop traversal as soon as the cap is reached, including on warning-only paths.
struct IssueLimitReached {};
void add_issue(std::vector<Issue>& issues, Issue issue);
Issue error(std::string code, std::string message, std::string path = "");
std::string pointer_token(std::string_view token);
// Checked evaluation visits independent operands and reports every failure.
// The perf operation distinguishes unavailable design stats from invalid formulas.
Result<double> evaluate_formula(const RulesSnapshot& rules, std::string_view name,
                                const Json& variables);
Result<double> evaluate_formula_operand(const Json& operand, const Json& variables,
                                        const std::string& path = "");
struct FormulaRange {
    double lower;
    double upper;
    bool integral = false;

    static FormulaRange point(double value) { return {value, value}; }
    static FormulaRange all();
    static std::optional<FormulaRange> finite(double lower, double upper);
};
using FormulaRanges = std::map<std::string, FormulaRange, std::less<>>;
// An empty range proves that the expression has no finite result for these inputs.
// When supplied, the first ordered input is at most the second.
std::optional<FormulaRange> bound_formula(const Json& operand, const FormulaRanges& variables,
    std::pair<std::string_view, std::string_view> ordered_inputs = {});
// Performance reuses child totals by normalized blueprint path.
using CarriedTotals = std::map<std::string, Json, std::less<>>;
// Import bounded parser output, applying load overrides before direct totals.
Result<ImportedDefinition> import_parsed_definition(const Json& input,
    const RulesSnapshot& rules, const SchemaSet& schemas,
    const Json& load_overrides, CarriedTotals* performance_totals = nullptr);
std::size_t character_count(std::string_view utf8);
} // namespace apsis::shipyard::detail
