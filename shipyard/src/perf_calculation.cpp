#include "perf_calculation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>

namespace apsis::shipyard::detail {
bool has_jump_fuel(double charges, const RulesSnapshot& rules) {
    const auto fuel_per_jump = rules.data().at("performance").at("jumpFuelPerJump").get<double>();
    const auto epsilon = rules.data().at("numeric").at("epsilon").get<double>();
    return charges > 0 && charges - fuel_per_jump >= -epsilon;
}

namespace {
struct FormulaFailure {};

bool uses_variable(const Json& expression, std::string_view variable) {
    if (!expression.is_array()) return expression == variable;
    return std::any_of(expression.begin() + 1, expression.end(), [&](const Json& operand) {
        return uses_variable(operand, variable);
    });
}

FormulaRanges point_ranges(const Json& variables) {
    FormulaRanges ranges;
    for (const auto& [name, value] : variables.items()) {
        ranges.emplace(name, FormulaRange::point(value.get<double>()));
    }
    return ranges;
}

double repeated_sum(double increment, double copies) {
    double total = 0;
    while (copies > 0) {
        const auto next = total + increment;
        if (next == total || !std::isfinite(next)) return next;
        const auto step = next - total;
        int exponent = 0, next_exponent = 0;
        std::frexp(total, &exponent);
        std::frexp(next, &next_exponent);
        total = next;
        --copies;

        // At fixed binary64 spacing, addition has a constant rounded step once
        // two steps agree, including ties rounded to even. Stop before the spacing changes.
        if (copies == 0 || exponent != next_exponent || (total + increment) - total != step) continue;
        const auto last = exponent == std::numeric_limits<double>::max_exponent
            ? std::numeric_limits<double>::max() : std::nextafter(std::ldexp(1.0, exponent), 0.0);
        auto steps = std::min(copies, std::floor((last - total) / step));
        if (std::fma(steps, step, total) > last) --steps;
        total = std::fma(steps, step, total);
        copies -= steps;
    }
    return total;
}

struct Calculator {
    const RulesSnapshot& snapshot;
    const Json& rules;
    const Json& blueprint;
    const Json& totals;
    const Json& policy;
    const Json& loads;
    std::vector<Issue> issues;
    std::map<std::string, const Json*, std::less<>> parts;
    double thrust = 0, burn_rate = 0;
    double supply = 0, idle = 0, cruise = 0, jump = 0;
    std::size_t module_count = 0, engine_count = 0, life_support_count = 0;
    bool exhaust_unavailable = false;
    Json drives = Json::array();
    double drive_cost = 0;

    Calculator(const Json& input, const Json& direct_totals, const RulesSnapshot& active)
        : snapshot(active), rules(active.data()),
          blueprint(input), totals(direct_totals),
          policy(rules.at("performance")), loads(blueprint.at("loads")) {
        for (const auto& part : rules.at("parts")) {
            parts.emplace(part.at("id").get<std::string>(), &part);
        }
        for (std::size_t d = 0; d < blueprint.at("decks").size(); ++d) {
            const auto& deck = blueprint.at("decks")[d];
            for (const auto& module : deck.at("modules")) {
                ++module_count;
                const auto& part = *parts.at(module.at("type").get<std::string>());
                const auto system = part.value("system", std::string());
                engine_count += system == "engine";
                life_support_count += system == "lifeSupport";
                thrust += part.value("thrustKN", 0.0);
                burn_rate += part.value("burnRate", 0.0);
                supply += part.value("generation", 0.0);
                idle += part.at("powerModes").at("idle").get<double>();
                cruise += part.at("powerModes").at("cruise").get<double>();
                jump += part.at("powerModes").at("jump").get<double>();
                if (system == "jumpDrive") {
                    drive_cost += part.at("cost").get<double>();
                    drives.push_back({{"deck", d}, {"moduleId", module.at("id")},
                        {"part", part.at("id")}, {"rating", part.contains("effect") ? part.at("effect").value("rating", 0.0) : 0.0},
                        {"cost", part.at("cost")}});
                }
            }
        }
    }

    double number(const std::string& key) const { return totals.at(key).get<double>(); }

    std::string severity(const std::string& code) const {
        const auto& checks = rules.at("validation").at("checks");
        return checks.contains(code) ? checks.at(code).at("severity").get<std::string>() : "warning";
    }

    void advisory(const std::string& code, std::string message,
                  std::string path, Json details = Json::object()) {
        details["rule"] = "/validation/checks/" + code;
        add_issue(issues, {code, severity(code), std::move(message), std::move(path), std::move(details)});
    }

    bool near_less(double left, double right) const {
        return left - right < -snapshot.data().at("numeric").at("epsilon").get<double>();
    }

    double floor_capacity() const {
        const auto& grid = rules.at("grid");
        return grid.at("w").get<double>() * grid.at("h").get<double>() *
            rules.at("limits").at("maxDecks").get<double>();
    }

    FormulaRange part_total_range(const char* field) const {
        double maximum = 0;
        for (const auto& part : rules.at("parts"))
            maximum = std::max(maximum, part.value(field, 0.0));
        // maxModuleId is the inclusive upper ID; valid IDs start at zero.
        const auto count = std::min(floor_capacity(),
            rules.at("limits").at("maxModuleId").get<double>() + 1.0);
        // Every accepted design has at most this many modules. Adding the
        // largest contribution at every step bounds even mixed catalogs and
        // preserves the rounding of the calculator's accumulation.
        return {0, std::min(repeated_sum(maximum, count), std::numeric_limits<double>::max())};
    }

    std::optional<FormulaRange> positive_burn_range() const {
        // Contributions are nonnegative. Any positive total is at least the
        // smallest positive catalog contribution, even for mixed engines.
        auto minimum = std::numeric_limits<double>::infinity();
        for (const auto& part : rules.at("parts")) {
            const auto rate = part.value("burnRate", 0.0);
            if (rate > 0) minimum = std::min(minimum, rate);
        }
        return FormulaRange::finite(minimum, part_total_range("burnRate").upper);
    }

    std::optional<FormulaRange> rounded_range(std::string_view name, const FormulaRanges& inputs) const {
        const auto range = bound_formula(rules.at("formulas").at(name), inputs);
        if (!range) return std::nullopt;
        constexpr auto largest = std::numeric_limits<double>::max();
        const auto round_bound = [&](double value) {
            // An overflowing endpoint does not make the whole range
            // unresolvable. Keep a conservative finite bound so that the
            // representable portion of the input domain remains available.
            if (std::isinf(value)) return std::copysign(largest, value);
            try {
                return round_computed(value, snapshot);
            } catch (const std::overflow_error&) {
                return std::copysign(largest, value);
            }
        };
        auto rounded = FormulaRange::finite(round_bound(range->lower), round_bound(range->upper));
        if (rounded) rounded->integral = rules.at("numeric").at("precision") == 0;
        return rounded;
    }

    std::optional<FormulaRange> design_mass_range(bool loaded) const {
        const auto structure = rounded_range("structureMass",
            {{"floorCount", {0, floor_capacity()}},
             {"floorMass", FormulaRange::point(rules.at("floor").at("mass").get<double>())}});
        if (!structure) return std::nullopt;
        // Bound componentMass by the total that accepted designs can contain.
        // An unconstrained range invents values outside the catalog's input
        // domain and prevents useful endpoint witnesses from being checked.
        const auto catalog_components = part_total_range("mass");
        const auto components = catalog_components;
        const auto dry = rounded_range("dryMass", {{"structureMass", *structure}, {"componentMass", components}});
        if (!loaded || !dry) return dry;
        // A zero current load must not rule out the other valid load
        // fractions. Bound the formula inputs by this design's capacities,
        // using the same units as scenario(): cargo units and jump charges,
        // not fractions. The intermediate load masses are not rounded until
        // the loadedMass formula is evaluated.
        const auto cargo = bound_formula(rules.at("formulas").at("cargoMass"),
            {{"cargoUnits", {0, number("cargo") + number("hidden")}},
             {"cargoMassPerUnit", FormulaRange::point(policy.at("cargoMassPerUnit").get<double>())}});
        const auto jump_fuel = bound_formula(rules.at("formulas").at("jumpFuelMass"),
            {{"jumpFuelCharges", {0, number("fuel")}},
             {"jumpFuelMassPerCharge", FormulaRange::point(policy.at("jumpFuelMassPerCharge").get<double>())}});
        if (!cargo || !jump_fuel) return std::nullopt;
        const auto carried_load = number("carriedCurrentMass") - number("carriedDryMass");
        const FormulaRange carried{std::min(0.0, carried_load), std::max(0.0, carried_load)};
        const FormulaRange sublight{0, number("sublightFuel")};
        return rounded_range("loadedMass",
            {{"dryMass", *dry}, {"cargoMass", *cargo}, {"jumpFuelMass", *jump_fuel},
             {"sublightFuelMass", sublight}, {"carriedLoadMass", carried}});
    }

    Json cargo_inputs(double fraction) const {
        return {{"cargoUnits", (number("cargo") + number("hidden")) * fraction},
                {"cargoMassPerUnit", policy.at("cargoMassPerUnit")}};
    }

    Json jump_fuel_inputs(double charges) const {
        return {{"jumpFuelCharges", charges},
                {"jumpFuelMassPerCharge", policy.at("jumpFuelMassPerCharge")}};
    }

    static std::string_view unavailable_input(std::string_view name) {
        if (name == "acceleration" || name == "range") return "mass";
        if (name == "fuelToDryMassRatio") return "dryMass";
        if (name == "deltaV") return "endMass";
        return "burnRate";
    }

    bool design_failure(const Issue& issue, std::string_view name, const Json& variables) const {
        if (issue.code != "formula_error") return false;
        const auto& node = rules.at(Json::json_pointer(issue.path));
        if (node == "exhaustVelocity") return name == "deltaV" && exhaust_unavailable;
        const auto operation = issue.details.value("operator", std::string());
        const bool logarithm = operation == "ln";
        if (logarithm) {
            if (issue.details.at("operand") != 0) return false;
        } else if (operation != "div") {
            return false;
        }

        const auto input = unavailable_input(name);
        if (input == "burnRate" && engine_count != 0) return false;
        if (variables.at(input) != 0) return false;

        const auto& operand = node[logarithm ? 1 : 2];
        return uses_variable(operand, input) ||
            (name == "deltaV" && variables.at("startMass") == 0 && uses_variable(operand, "startMass"));
    }

    bool formula_can_resolve(std::string_view name, const Json& variables,
                             bool needs_design_input, bool needs_exhaust) const {
        auto ranges = point_ranges(variables);
        const auto input = unavailable_input(name);
        if (needs_design_input && input == "burnRate") {
            const auto burn = positive_burn_range();
            if (!burn) return false;
            ranges.at("burnRate") = *burn;
        } else if (needs_design_input && name == "deltaV") {
            const auto start = ranges.at("startMass").upper;
            if (start == 0) {
                const auto mass = design_mass_range(true);
                if (!mass) return false;
                ranges.at("startMass") = *mass;
            }
            const auto start_range = ranges.at("startMass");
            const auto end = FormulaRange::finite(
                start_range.lower - part_total_range("sublightCapacity").upper, start_range.upper);
            if (!end) return false;
            ranges.at("endMass") = *end;
        } else if (needs_design_input) {
            const auto mass = design_mass_range(input != "dryMass");
            if (!mass) return false;
            ranges.at(std::string(input)) = *mass;
        }
        if (ranges.contains("thrust")) ranges.at("thrust") = part_total_range("thrustKN");
        if (needs_exhaust) {
            // The dependency is unavailable because its current burn rate is
            // zero. Bound its computable design domain instead: a positive
            // total cannot be smaller than the least positive catalog rate.
            const auto positive_burn = positive_burn_range();
            if (!positive_burn) return false;
            const auto exhaust = bound_formula(rules.at("formulas").at("exhaustVelocity"),
                {{"thrust", part_total_range("thrustKN")}, {"burnRate", *positive_burn}});
            if (!exhaust) return false;
            ranges.emplace("exhaustVelocity", *exhaust);
        }
        const auto& expression = rules.at("formulas").at(name);
        const auto resolves = [&] {
            if (name == "deltaV")
                return bound_formula(expression, ranges, {"endMass", "startMass"}).has_value();
            return bound_formula(expression, ranges).has_value();
        };
        if (resolves()) return true;

        // Interval arithmetic can reject a wide input domain because its
        // divisor range includes zero. Subdivide that domain until a finite
        // subrange proves a witness, or all subranges are proven invalid.
        // A bounded search that cannot prove either result keeps F10 strict.
        if (needs_design_input && ranges.contains(input)) {
            const auto domain = ranges.at(std::string(input));
            std::vector<FormulaRange> pending{domain};
            constexpr std::size_t max_subranges = 8192;
            std::size_t examined = 0;
            bool unresolved = false;
            while (!pending.empty() && examined++ < max_subranges) {
                const auto current = pending.back();
                pending.pop_back();
                if (current.integral) {
                    // Integral inputs have no legal witnesses between adjacent
                    // integers. Keep every child range aligned to the discrete
                    // domain so fractional-only results cannot prove availability.
                    const auto lower = std::ceil(current.lower);
                    const auto upper = std::floor(current.upper);
                    if (lower > upper) continue;
                    const FormulaRange integral_range{lower, upper, true};
                    ranges.at(std::string(input)) = integral_range;
                    if (resolves()) return true;
                    if (lower == upper) continue;
                    const auto midpoint = std::floor(lower / 2 + upper / 2);
                    if (midpoint < lower || midpoint >= upper) continue;
                    pending.push_back({midpoint + 1, upper, true});
                    pending.push_back({lower, midpoint, true});
                    continue;
                }
                ranges.at(std::string(input)) = current;
                if (resolves()) return true;
                const auto midpoint = current.lower / 2 + current.upper / 2;
                if (midpoint == current.lower || midpoint == current.upper) {
                    unresolved = true;
                    continue;
                }
                pending.push_back({midpoint, current.upper, current.integral});
                pending.push_back({current.lower, midpoint, current.integral});
            }
            // Only a concrete finite witness can establish that this formula
            // is unavailable for some legal design. An exhausted or
            // unsplittable search is inconclusive, so keep F10 strict.
            if (unresolved || !pending.empty()) return false;
        }
        return false;
    }

    static Json metric(const std::optional<double>& value) {
        return value ? Json(*value) : Json("n/a");
    }

    std::optional<double> formula(std::string_view name, const Json& variables,
                                  const std::string& output_path, bool allow_unavailable = false) {
        auto result = evaluate_formula(snapshot, name, variables);
        if (result.ok()) return *result.value;
        Json evaluations = Json::array();
        bool rejected = false;
        bool needs_design_input = false;
        bool needs_exhaust = false;
        const Issue* truncated = nullptr;
        for (auto& issue : result.issues) {
            if (issue.code == "issues_truncated") { truncated = &issue; continue; }
            if (allow_unavailable && design_failure(issue, name, variables)) {
                Json evaluation = {{"formula", name}, {"formulaPath", issue.path}};
                if (issue.details.contains("operator")) evaluation["operator"] = issue.details.at("operator");
                if (issue.details.contains("operand")) evaluation["operand"] = issue.details.at("operand");
                if (issue.details.contains("denominator")) evaluation["denominator"] = issue.details.at("denominator");
                if (rules.at(Json::json_pointer(issue.path)).is_string()) {
                    needs_exhaust = true;
                    evaluation["dependency"] = "exhaustVelocity";
                } else needs_design_input = true;
                evaluations.push_back(std::move(evaluation));
            } else {
                issue.details["outputPath"] = output_path;
                add_issue(issues, std::move(issue));
                rejected = true;
            }
        }
        if (truncated) {
            add_issue(issues, *truncated);
            throw IssueLimitReached{};
        }
        if (rejected || evaluations.empty()) throw FormulaFailure{};
        // Reject only when the full expression has no finite result over the
        // design input bounds. A nonempty range can include unattainable inputs.
        if (!formula_can_resolve(name, variables, needs_design_input, needs_exhaust)) {
            const auto path = "/formulas/" + std::string(name);
            const bool has_root_error = std::any_of(result.issues.begin(), result.issues.end(),
                [&](const Issue& issue) { return issue.path == path; });
            if (!has_root_error) {
                auto issue = error("formula_error", "Formula has no finite result within the design input bounds.", path);
                issue.details["outputPath"] = output_path;
                add_issue(issues, std::move(issue));
            }
            for (auto& issue : result.issues) {
                issue.details["outputPath"] = output_path;
                add_issue(issues, std::move(issue));
            }
            throw FormulaFailure{};
        }
        add_issue(issues, {"stat_unavailable", "warning", "This design does not define the stat; its value is n/a.",
            output_path, {{"finding", "F20"}, {"evaluations", std::move(evaluations)}}});
        return std::nullopt;
    }

    double required(std::string_view name, const Json& variables, const std::string& output_path) {
        return *formula(name, variables, output_path);
    }

    Json power() const {
        return {{"supply", supply}, {"idle", idle}, {"cruise", cruise}, {"jump", jump},
            {"marginIdle", supply - idle}, {"marginCruise", supply - cruise}, {"marginJump", supply - jump}};
    }

    Json scenario(const std::string& name, const Json& fractions, double carried_load, double endurance) {
        const auto path = "/performance/scenarios/" + name;
        const auto cargo_mass = required("cargoMass", cargo_inputs(fractions.at("cargo").get<double>()), path + "/cargoMass");
        const auto charges = number("fuel") * fractions.at("jumpFuel").get<double>();
        const auto jump_mass = required("jumpFuelMass", jump_fuel_inputs(charges), path + "/jumpFuelMass");
        const auto sublight_mass = number("sublightFuel") * fractions.at("sublightFuel").get<double>();
        const Json load_inputs = {{"dryMass", totals.at("dryMass")},
            {"cargoMass", cargo_mass}, {"jumpFuelMass", jump_mass}, {"sublightFuelMass", sublight_mass},
            {"carriedLoadMass", carried_load}};
        const auto mass = round_computed(required("loadedMass", load_inputs, path + "/mass"), snapshot);
        Json result = {{"mass", mass}, {"thrust", thrust}, {"cargoMass", cargo_mass},
            {"jumpFuelMass", jump_mass}, {"sublightFuelMass", sublight_mass}, {"carriedLoadMass", carried_load},
            {"loads", fractions}, {"jumpCharges", charges}, {"endurance", endurance}, {"power", power()}};
        const auto acceleration = formula("acceleration", {{"thrust", thrust}, {"mass", mass}}, path + "/acceleration", true);
        result["acceleration"] = metric(acceleration);
        const auto range = formula("range", {{"rating", totals.at("rating")}, {"massReference", policy.at("massReference")},
            {"mass", mass}}, path + "/range", true);
        result["range"] = metric(range);
        result["jumpCount"] = required("jumpCount", {{"fuel", charges}, {"fuelPerJump", policy.at("jumpFuelPerJump")}}, path + "/jumpCount");
        return result;
    }

    void check_finite(const Json& value, const std::string& path) {
        if (value.is_number() && !std::isfinite(value.get<double>())) {
            add_issue(issues, error("nonfinite_performance", "A performance result is not finite.", path));
            throw FormulaFailure{};
        }
        if (value.is_structured()) {
            for (const auto& [key, child] : value.items()) check_finite(child, path + "/" + pointer_token(key));
        }
    }

    Json calculate() {
        const auto endurance = required("endurance", {{"baseDays", life_support_count ? policy.at("baseLifeSupportDays") : Json(0)},
            {"suitDays", life_support_count ? policy.at("suitReserveDays") : Json(0)},
            {"reserves", life_support_count ? totals.at("lifeReserve") : Json(0)},
            {"reserveDays", policy.at("reserveLifeSupportDays")}}, "/performance/endurance");
        const auto carried_load = number("carriedCurrentMass") - number("carriedDryMass");
        Json scenarios = Json::object();
        scenarios["current"] = scenario("current", loads, carried_load, endurance);
        for (const auto* name : {"empty", "half", "full"}) {
            const auto fraction = policy.at("scenarioFractions").at(name).get<double>();
            scenarios[name] = scenario(name, {{"cargo", fraction}, {"jumpFuel", fraction}, {"sublightFuel", fraction}},
                carried_load * fraction, endurance);
        }
        const auto current = scenarios.at("current");
        Json sublight = {{"capacity", totals.at("sublightFuel")}, {"current", current.at("sublightFuelMass")}, {"burnRate", burn_rate}};
        const auto full_burn = formula("burnSeconds", {{"fuel", totals.at("sublightFuel")}, {"burnRate", burn_rate}}, "/performance/sublight/fullBurnSeconds", true);
        sublight["fullBurnSeconds"] = metric(full_burn);
        const auto current_burn = formula("burnSeconds", {{"fuel", current.at("sublightFuelMass")}, {"burnRate", burn_rate}}, "/performance/sublight/currentBurnSeconds", true);
        sublight["currentBurnSeconds"] = metric(current_burn);
        const auto exhaust = formula("exhaustVelocity", {{"thrust", thrust}, {"burnRate", burn_rate}}, "/performance/sublight/exhaustVelocity", true);
        exhaust_unavailable = !exhaust;
        sublight["exhaustVelocity"] = metric(exhaust);
        Json delta_variables = {{"startMass", current.at("mass")},
            {"endMass", current.at("mass").get<double>() - current.at("sublightFuelMass").get<double>()}};
        if (exhaust) delta_variables["exhaustVelocity"] = *exhaust;
        const auto delta_v = formula("deltaV", delta_variables, "/performance/sublight/deltaV", true);
        sublight["deltaV"] = metric(delta_v);
        const auto fuel_mass = required("fuelCapacityMass", {{"sublightCapacity", totals.at("sublightFuel")},
            {"jumpCapacity", totals.at("fuel")}, {"jumpFuelMassPerCharge", policy.at("jumpFuelMassPerCharge")}}, "/performance/fuelCapacityMass");
        const auto fuel_ratio = formula("fuelToDryMassRatio", {{"fuelMass", fuel_mass}, {"dryMass", totals.at("dryMass")}}, "/performance/fuelToDryMassRatio", true);
        Json result = {{"dryMass", totals.at("dryMass")}, {"currentMass", current.at("mass")}, {"thrust", thrust},
            {"rating", totals.at("rating")}, {"scenarios", std::move(scenarios)}, {"sublight", std::move(sublight)},
            {"endurance", endurance}, {"fuelCapacityMass", fuel_mass}, {"power", power()}, {"loads", loads},
            {"jump", {{"capacity", totals.at("fuel")}, {"current", current.at("jumpCharges")},
                {"massPerCharge", policy.at("jumpFuelMassPerCharge")}, {"fuelPerJump", policy.at("jumpFuelPerJump")},
                {"maxRangeJumps", required("jumpCount", {{"fuel", totals.at("fuel")}, {"fuelPerJump", policy.at("jumpFuelPerJump")}}, "/performance/jump/maxRangeJumps")},
                {"currentJumps", current.at("jumpCount")}, {"driveCosts", drives}, {"driveCost", drive_cost}}}};
        result["fuelToDryMassRatio"] = metric(fuel_ratio);
        for (const auto* key : {"acceleration", "range", "cargoMass", "jumpFuelMass", "sublightFuelMass", "carriedLoadMass"}) {
            if (current.contains(key)) result[key] = current.at(key);
        }
        if (current.at("acceleration").is_number()) {
            double best = -std::numeric_limits<double>::infinity();
            for (const auto& band : policy.at("accelerationBands")) {
                const auto minimum = band.at("min").get<double>();
                if (minimum <= current.at("acceleration").get<double>() && minimum >= best) {
                    result["accelerationRating"] = band.at("label"); best = minimum;
                }
            }
        } else result["accelerationRating"] = "n/a";
        const bool ship = blueprint.at("buildType") == "ship";
        const bool acceleration_known = current.at("acceleration").is_number();
        const bool weak = acceleration_known && near_less(current.at("acceleration"), policy.at("underpoweredAcceleration"));
        if (!ship) result["underpowered"] = false;
        else if (near_less(supply, idle) || near_less(supply, cruise) || near_less(supply, jump)) result["underpowered"] = true;
        else result["underpowered"] = acceleration_known ? Json(weak) : Json("n/a");
        for (const auto& [phase, demand] : std::map<std::string, double>{{"idle", idle}, {"cruise", cruise}, {"jump", jump}}) {
            if (near_less(supply, demand)) advisory("power_shortfall", "Demand exceeds the active rules' available power supply.",
                "/performance/power/" + phase, {{"phase", phase}, {"supply", supply}, {"demand", demand}});
        }
        if (ship && weak) advisory("weak_acceleration", "Current acceleration is below the active rules' advisory threshold.",
            "/performance/acceleration", {{"acceleration", current.at("acceleration")}, {"threshold", policy.at("underpoweredAcceleration")}});
        if (engine_count && current.at("sublightFuelMass").get<double>() <= 0) advisory("no_sublight_fuel", "Engines are fitted without loaded sublight propellant.", "/performance/sublight/current");
        if (!drives.empty() && !has_jump_fuel(current.at("jumpCharges"), snapshot)) advisory("no_jump_fuel", "A jump drive is fitted with fewer than one jump's fuel currently loaded.", "/performance/jump/current");
        if (number("shield") > policy.at("advisoryShieldCount").get<double>() || number("weapon") > policy.at("advisoryWeaponCount").get<double>()) advisory("excess_defence", "Defence equipment exceeds the active rules' advisory counts.", "/performance");
        for (const auto& [code, rule] : rules.at("advisories").items()) {
            const auto& types = rule.at("buildTypes");
            if (std::find(types.begin(), types.end(), blueprint.at("buildType")) == types.end()) continue;
            const bool applies = (code == "many_engines" && engine_count >= rule.at("minEngineCount").get<double>()) ||
                (code == "large_fuel_capacity" && fuel_ratio && !near_less(*fuel_ratio, rule.at("minFuelToDryMassRatio"))) ||
                (code == "no_cargo" && module_count >= rule.at("minModuleCount").get<double>() &&
                    number("cargo") + number("hidden") <= rule.at("maxCargoCapacity").get<double>());
            if (applies) advisory(code, rule.at("text"), "/performance");
        }
        check_finite(result, "/performance");
        return result;
    }
};
} // namespace

Result<Json> calculate_performance(const Json& blueprint, const Json& totals,
                                   const RulesSnapshot& rules, const CarriedTotals& carried_totals,
                                   const std::string& blueprint_path) {
    Calculator calculator(blueprint, totals, rules);
    try {
        auto performance = calculator.calculate();
        Json carried = Json::array();
        bool rejected_child = false;
        std::size_t child_index = 0;
        const auto& decks = blueprint.at("decks");
        for (std::size_t d = 0; d < decks.size(); ++d) {
            const auto& modules = decks[d].at("modules");
            for (std::size_t m = 0; m < modules.size(); ++m) {
                const auto& module = modules[m];
                if (!module.contains("craft") || module.at("craft").is_null()) continue;
                const auto suffix = "/decks/" + std::to_string(d) + "/modules/" + std::to_string(m) + "/craft";
                const auto child_path = "/blueprint" + suffix;
                const auto totals_path = blueprint_path + suffix;
                const auto output_path = "/performance/carriedCraft/" + std::to_string(child_index++) + "/performance";
                auto calculated = calculate_performance(module.at("craft"), carried_totals.at(totals_path),
                    rules, carried_totals, totals_path);
                const auto append = [&](std::vector<Issue> child_issues) {
                    const Issue* truncated = nullptr;
                    for (auto& issue : child_issues) {
                        if (issue.code == "issues_truncated") { truncated = &issue; continue; }
                        if (issue.path.starts_with("/performance")) {
                            issue.path = output_path + issue.path.substr(std::string("/performance").size());
                        } else if (issue.path.starts_with("/blueprint")) {
                            issue.path = child_path + issue.path.substr(std::string("/blueprint").size());
                        }
                        if (issue.details.contains("outputPath")) {
                            auto path = issue.details.at("outputPath").get<std::string>();
                            if (path.starts_with("/performance")) issue.details["outputPath"] = output_path + path.substr(std::string("/performance").size());
                        }
                        if (issue.details.contains("childBlueprintPath")) {
                            const auto nested = issue.details.at("childBlueprintPath").get<std::string>();
                            issue.details["childBlueprintPath"] = child_path + nested.substr(std::string("/blueprint").size());
                        } else issue.details["childBlueprintPath"] = child_path;
                        add_issue(calculator.issues, std::move(issue));
                    }
                    if (truncated) {
                        add_issue(calculator.issues, *truncated);
                        throw IssueLimitReached{};
                    }
                };
                append(std::move(calculated.issues));
                if (!calculated.ok()) { rejected_child = true; continue; }
                carried.push_back({{"deck", d}, {"moduleId", module.at("id")},
                    {"name", module.at("craft").at("name")}, {"performance", std::move(*calculated.value)}});
            }
        }
        performance["carriedCraft"] = std::move(carried);
        sort_issues(calculator.issues);
        if (rejected_child) return {std::nullopt, std::move(calculator.issues)};
        return {std::move(performance), std::move(calculator.issues)};
    } catch (const FormulaFailure&) {
        sort_issues(calculator.issues);
        return {std::nullopt, std::move(calculator.issues)};
    } catch (const IssueLimitReached&) {
        // Stop scenarios and carried-craft traversal, including warning-only paths.
    } catch (const std::invalid_argument&) {
        try {
            add_issue(calculator.issues, error("nonfinite_performance", "A performance mass cannot be rounded to a finite value.", "/performance"));
        } catch (const IssueLimitReached&) {}
    } catch (const std::overflow_error&) {
        try {
            add_issue(calculator.issues, error("nonfinite_performance", "A performance mass exceeds the numeric rounding range.", "/performance"));
        } catch (const IssueLimitReached&) {}
    }
    sort_issues(calculator.issues);
    return {std::nullopt, std::move(calculator.issues)};
}
} // namespace apsis::shipyard::detail
