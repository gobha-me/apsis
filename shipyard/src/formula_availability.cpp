#include "formula_availability.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace apsis::shipyard::detail {
namespace {
constexpr double infinity = std::numeric_limits<double>::infinity();

FormulaRange range(double low, double high) {
    if (std::isnan(low) || std::isnan(high)) return {};
    return {low, high};
}

bool zero(FormulaRange value) {
    return value.low == 0 && value.high == 0;
}

double product(double left, double right) {
    // Range endpoints can be infinite, but formula operands must be finite.
    return left == 0 || right == 0 ? 0 : left * right;
}

FormulaRange multiply(FormulaRange left, FormulaRange right) {
    const std::array endpoints{product(left.low, right.low), product(left.low, right.high),
                               product(left.high, right.low), product(left.high, right.high)};
    const auto [minimum, maximum] = std::ranges::minmax(endpoints);
    return {minimum, maximum};
}

FormulaRange reciprocal(FormulaRange value) {
    if (value.low >= 0) return {1 / value.high, value.low == 0 ? infinity : 1 / value.low};
    if (value.high <= 0) return {value.high == 0 ? -infinity : 1 / value.high, 1 / value.low};
    return {};
}

FormulaRange divide(FormulaRange numerator, FormulaRange denominator) {
    if (denominator.low > 0 || denominator.high < 0) {
        const std::array endpoints{numerator.low / denominator.low, numerator.low / denominator.high,
                                   numerator.high / denominator.low, numerator.high / denominator.high};
        if (std::ranges::any_of(endpoints, [](double value) { return std::isnan(value); })) return {};
        const auto [minimum, maximum] = std::ranges::minmax(endpoints);
        return {minimum, maximum};
    }
    return multiply(numerator, reciprocal(denominator));
}

class DomainCheck {
public:
    DomainCheck(const Json& variables, const FormulaRanges& ranges, const std::vector<Issue>& concrete_faults)
        : variables_(variables), ranges_(ranges) {
        for (const auto& issue : concrete_faults) paths_.insert(issue.path);
    }

    FormulaRange visit(const Json& node, const std::string& path) {
        if (node.is_number()) {
            const double value = node;
            return {value, value};
        }
        if (node.is_string()) {
            const auto& key = node.get_ref<const std::string&>();
            if (const auto choice = ranges_.find(key); choice != ranges_.end()) {
                if (!variables_.contains(key)) dependent(path);
                return choice->second;
            }
            const double value = variables_.at(key);
            return {value, value};
        }

        std::vector<FormulaRange> inputs;
        inputs.reserve(node.size() - 1);
        for (std::size_t index = 1; index < node.size(); ++index)
            inputs.push_back(visit(node[index], path + "/" + std::to_string(index)));

        const auto& op = node[0].get_ref<const std::string&>();
        if (op == "div") {
            const auto denominator = inputs[1];
            if (zero(denominator)) {
                fault(path, "Formula divides by zero independently of the unavailable input.",
                      {{"operator", "div"}, {"denominator", 0}});
                return {};
            }
            dependent(path);
            return divide(inputs[0], denominator);
        }
        if (op == "ln") {
            const auto operand = inputs[0];
            if (operand.high <= 0) {
                fault(path, "Formula logarithm requires a positive operand independently of the unavailable input.",
                      {{"operator", "ln"}, {"operand", operand.high}});
                return {};
            }
            dependent(path);
            return {operand.low <= 0 ? -infinity : std::log(operand.low), std::log(operand.high)};
        }
        if (op == "sub") {
            if (node[1] == node[2]) return {0, 0};
            return range(inputs[0].low - inputs[1].high, inputs[0].high - inputs[1].low);
        }
        if (op == "floor") return {std::floor(inputs[0].low), std::floor(inputs[0].high)};

        auto combined = inputs.front();
        for (std::size_t index = 1; index < inputs.size(); ++index) {
            const auto next = inputs[index];
            if (op == "add") combined = range(combined.low + next.low, combined.high + next.high);
            else if (op == "mul") combined = multiply(combined, next);
            else if (op == "min") combined = {std::min(combined.low, next.low), std::min(combined.high, next.high)};
            else if (op == "max") combined = {std::max(combined.low, next.low), std::max(combined.high, next.high)};
        }
        return combined;
    }

    FormulaAvailability result;

private:
    void dependent(const std::string& path) {
        if (paths_.contains(path)) result.dependent_faults.insert(path);
    }

    void fault(const std::string& path, std::string message, Json details) {
        add_issue(result.independent_faults, {"formula_error", "error", std::move(message), path, std::move(details)});
    }

    const Json& variables_;
    const FormulaRanges& ranges_;
    std::set<std::string_view, std::less<>> paths_;
};
} // namespace

FormulaAvailability formula_availability(const Json& formula, const Json& variables,
                                         const FormulaRanges& ranges, const std::string& path,
                                         const std::vector<Issue>& concrete_faults) {
    DomainCheck check(variables, ranges, concrete_faults);
    try {
        check.visit(formula, path);
    } catch (const IssueLimitReached&) {
        // Keep the terminal marker written by add_issue.
    }
    return std::move(check.result);
}
} // namespace apsis::shipyard::detail
