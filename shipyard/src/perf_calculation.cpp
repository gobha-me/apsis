#include "perf_calculation.hpp"
#include "formula_availability.hpp"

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
constexpr std::string_view unavailable = "n/a";

Json stat(std::optional<double> value) {
    return value ? Json(*value) : Json(unavailable);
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

    double max_burn_rate() const {
        const auto& grid = rules.at("grid");
        const auto& limits = rules.at("limits");
        const double modules = std::min(limits.at("maxModuleId").get<double>(),
            grid.at("w").get<double>() * grid.at("h").get<double>() * limits.at("maxDecks").get<double>());
        double largest = 0;
        for (const auto& [id, part] : parts) {
            largest = std::max(largest, part->value("burnRate", 0.0));
        }
        // Allow for roundoff from sequentially adding as many finite rates as
        // the importer permits. Across very large custom grids, use a loose bound.
        if (largest == 0) return 0;
        const double roundoff = modules * std::numeric_limits<double>::epsilon();
        if (roundoff >= 1) return std::numeric_limits<double>::infinity();
        return std::nextafter(modules * largest / (1 - roundoff), std::numeric_limits<double>::infinity());
    }

    FormulaRanges ranges(std::string_view name, const Json& variables) const {
        FormulaRanges result;
        const auto when_zero = [&](const char* key) {
            if (variables.at(key) == 0)
                result.emplace(key, FormulaRange{0, std::numeric_limits<double>::infinity()});
        };
        if (name == "acceleration" || name == "range") when_zero("mass");
        if (name == "fuelToDryMassRatio") when_zero("dryMass");
        if (name == "deltaV") {
            when_zero("startMass");
            when_zero("endMass");
            if (!variables.contains("exhaustVelocity")) result.emplace("exhaustVelocity", FormulaRange{});
        }
        if ((name == "burnSeconds" || name == "exhaustVelocity") && engine_count == 0 && burn_rate == 0)
            result.emplace("burnRate", FormulaRange{0, max_burn_rate()});
        return result;
    }

    std::optional<double> formula(std::string_view name, const Json& variables,
                                  const std::string& output_path, bool allow_unavailable = false) {
        auto result = evaluate_formula(snapshot, name, variables);
        if (result.ok()) return *result.value;
        const auto candidates = allow_unavailable ? ranges(name, variables) : FormulaRanges{};
        FormulaAvailability availability;
        if (!candidates.empty() && std::ranges::none_of(result.issues, [](const auto& issue) {
                return issue.code == "issues_truncated";
            })) {
            availability = formula_availability(rules.at("formulas").at(std::string(name)), variables,
                                                candidates, "/formulas/" + std::string(name), result.issues);
        }

        Json evaluations = Json::array();
        bool rejected = false;
        const auto reject = [&](Issue issue) {
            issue.details["outputPath"] = output_path;
            add_issue(issues, std::move(issue));
            rejected = true;
        };
        for (auto& issue : availability.independent_faults) {
            if (issue.code == "issues_truncated") {
                add_issue(issues, std::move(issue));
                throw IssueLimitReached{};
            }
            if (std::ranges::none_of(result.issues, [&](const auto& original) { return original.path == issue.path; }))
                reject(std::move(issue));
        }
        for (auto& issue : result.issues) {
            if (issue.code == "issues_truncated") {
                add_issue(issues, std::move(issue));
                throw IssueLimitReached{};
            }
            if (issue.code == "formula_error" && availability.dependent_faults.contains(issue.path) &&
                (issue.details.contains("operator") || issue.details.contains("variable"))) {
                Json evaluation = {{"formula", name}, {"formulaPath", issue.path}};
                for (const auto* key : {"operator", "operand", "denominator"}) {
                    if (issue.details.contains(key)) evaluation[key] = issue.details.at(key);
                }
                if (issue.details.contains("variable")) evaluation["dependency"] = issue.details.at("variable");
                evaluations.push_back(std::move(evaluation));
            } else {
                reject(std::move(issue));
            }
        }
        if (rejected || evaluations.empty()) throw FormulaFailure{};
        add_issue(issues, {"stat_unavailable", "warning", "The statistic is unavailable for this design.",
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
        const auto cargo_mass = required("cargoMass", {{"cargoUnits", (number("cargo") + number("hidden")) * fractions.at("cargo").get<double>()},
            {"cargoMassPerUnit", policy.at("cargoMassPerUnit")}}, path + "/cargoMass");
        const auto charges = number("fuel") * fractions.at("jumpFuel").get<double>();
        const auto jump_mass = required("jumpFuelMass", {{"jumpFuelCharges", charges},
            {"jumpFuelMassPerCharge", policy.at("jumpFuelMassPerCharge")}}, path + "/jumpFuelMass");
        const auto sublight_mass = number("sublightFuel") * fractions.at("sublightFuel").get<double>();
        const auto& dry_mass = totals.at("dryMass");
        const auto loaded_mass = round_computed(required("loadedMass", {{"dryMass", dry_mass},
            {"cargoMass", cargo_mass}, {"jumpFuelMass", jump_mass}, {"sublightFuelMass", sublight_mass},
            {"carriedLoadMass", carried_load}}, path + "/mass"), snapshot);
        Json result = {{"mass", loaded_mass}, {"thrust", thrust}, {"cargoMass", cargo_mass},
            {"jumpFuelMass", jump_mass}, {"sublightFuelMass", sublight_mass}, {"carriedLoadMass", carried_load},
            {"loads", fractions}, {"jumpCharges", charges}, {"endurance", endurance}, {"power", power()}};
        const auto acceleration = formula("acceleration", {{"thrust", thrust}, {"mass", dry_mass}}, path + "/acceleration", true);
        result["acceleration"] = stat(acceleration);
        const auto range = formula("range", {{"rating", totals.at("rating")}, {"massReference", policy.at("massReference")},
            {"mass", dry_mass}}, path + "/range", true);
        result["range"] = stat(range);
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
        sublight["fullBurnSeconds"] = stat(full_burn);
        const auto current_burn = formula("burnSeconds", {{"fuel", current.at("sublightFuelMass")}, {"burnRate", burn_rate}}, "/performance/sublight/currentBurnSeconds", true);
        sublight["currentBurnSeconds"] = stat(current_burn);
        const auto exhaust = formula("exhaustVelocity", {{"thrust", thrust}, {"burnRate", burn_rate}}, "/performance/sublight/exhaustVelocity", true);
        sublight["exhaustVelocity"] = stat(exhaust);
        Json delta_variables = {{"startMass", current.at("mass")},
            {"endMass", current.at("mass").get<double>() - current.at("sublightFuelMass").get<double>()}};
        if (exhaust) delta_variables["exhaustVelocity"] = *exhaust;
        const auto delta_v = formula("deltaV", delta_variables, "/performance/sublight/deltaV", true);
        sublight["deltaV"] = stat(delta_v);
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
        result["fuelToDryMassRatio"] = stat(fuel_ratio);
        for (const auto* key : {"acceleration", "range", "cargoMass", "jumpFuelMass", "sublightFuelMass", "carriedLoadMass"}) {
            result[key] = current.at(key);
        }
        const auto& acceleration = current.at("acceleration");
        if (acceleration.is_number()) {
            double best = -std::numeric_limits<double>::infinity();
            for (const auto& band : policy.at("accelerationBands")) {
                const auto minimum = band.at("min").get<double>();
                if (minimum <= acceleration.get<double>() && minimum >= best) {
                    result["accelerationRating"] = band.at("label"); best = minimum;
                }
            }
        } else {
            result["accelerationRating"] = unavailable;
        }
        const bool ship = blueprint.at("buildType") == "ship";
        const bool weak = acceleration.is_number() && near_less(acceleration, policy.at("underpoweredAcceleration"));
        const bool power_shortfall = near_less(supply, idle) || near_less(supply, cruise) || near_less(supply, jump);
        if (!ship || weak || power_shortfall || acceleration.is_number())
            result["underpowered"] = ship && (weak || power_shortfall);
        else
            result["underpowered"] = unavailable;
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
