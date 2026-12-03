#include "perf_calculation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <ranges>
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
struct WitnessSearchLimitReached {};
constexpr std::size_t design_probe_limit = 4096;
constexpr std::size_t mixed_triple_catalog_limit = 16;
constexpr std::size_t floor_search_node_limit = 4096;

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

double previous_count(double count) {
    return std::min(count - 1, std::nextafter(count, 0.0));
}

bool search_counts_impl(FormulaRange counts, const auto& may_resolve, const auto& works,
                        std::size_t& remaining_nodes) {
    if (remaining_nodes == 0) throw WitnessSearchLimitReached{};
    --remaining_nodes;
    if (counts.lower > counts.upper || !may_resolve(counts)) return false;
    const auto middle = std::floor(std::midpoint(counts.lower, counts.upper));
    // Only the scalar evaluator can confirm that a particular design resolves.
    if (works(middle)) return true;
    // Beyond binary64's exact integer range, advance by one representable count.
    const auto next = std::max(middle + 1, std::nextafter(middle, std::numeric_limits<double>::infinity()));
    // Probe the upper half first. Rule-defined bounds can be much larger than
    // the search budget, and lower-first traversal can spend the entire budget
    // below a valid witness near the upper bound.
    return search_counts_impl({next, counts.upper}, may_resolve, works, remaining_nodes) ||
        search_counts_impl({counts.lower, previous_count(middle)}, may_resolve, works, remaining_nodes);
}

bool search_counts(FormulaRange counts, const auto& may_resolve, const auto& works) {
    auto remaining_nodes = floor_search_node_limit;
    return search_counts_impl(counts, may_resolve, works, remaining_nodes);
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

    std::optional<double> loaded_mass(const Json& inputs) const {
        const auto loaded = evaluate_formula(snapshot, "loadedMass", inputs);
        if (!loaded.ok()) return std::nullopt;
        try {
            return round_computed(*loaded.value, snapshot);
        } catch (const std::overflow_error&) {
            return std::nullopt;
        }
    }

    // Use the same rounded formula chain as import and scenario calculation.
    std::optional<double> design_mass(double floors, double components, const Json* load_inputs) const {
        const auto structure = evaluate_formula(snapshot, "structureMass",
            {{"floorCount", floors}, {"floorMass", rules.at("floor").at("mass")}});
        if (!structure.ok()) return std::nullopt;
        try {
            const auto dry = evaluate_formula(snapshot, "dryMass",
                {{"structureMass", round_computed(*structure.value, snapshot)},
                 {"componentMass", round_computed(components, snapshot)}});
            if (!dry.ok()) return std::nullopt;
            const auto dry_mass = round_computed(*dry.value, snapshot);
            if (!load_inputs) return dry_mass;
            auto inputs = *load_inputs;
            inputs.at("dryMass") = dry_mass;
            return loaded_mass(inputs);
        } catch (const std::overflow_error&) {
            // A design whose mass cannot be rounded supplies no witness.
        }
        return std::nullopt;
    }

    std::optional<FormulaRange> design_mass_range(FormulaRange floors, const Json* load_inputs) const {
        const auto rounded_bound = [&](double value) {
            try {
                return round_computed(value, snapshot);
            } catch (const std::overflow_error&) {
                return std::copysign(std::numeric_limits<double>::infinity(), value);
            }
        };
        const auto mass_range = [&](const char* name, const FormulaRanges& inputs) -> std::optional<FormulaRange> {
            const auto result = bound_formula(rules.at("formulas").at(name), inputs);
            if (!result) return std::nullopt;
            return FormulaRange::finite(rounded_bound(result->lower), rounded_bound(result->upper));
        };
        const auto structure = mass_range("structureMass", {{"floorCount", floors},
            {"floorMass", FormulaRange::point(rules.at("floor").at("mass").get<double>())}});
        if (!structure) return std::nullopt;
        const auto dry = mass_range("dryMass", {{"structureMass", *structure},
            {"componentMass", FormulaRange::point(round_computed(number("componentMass"), snapshot))}});
        if (!dry || !load_inputs) return dry;
        auto inputs = point_ranges(*load_inputs);
        inputs.at("dryMass") = *dry;
        return mass_range("loadedMass", inputs);
    }

    double floor_capacity() const {
        const auto& grid = rules.at("grid");
        return grid.at("w").get<double>() * grid.at("h").get<double>() *
            rules.at("limits").at("maxDecks").get<double>();
    }

    double part_capacity(const Json& part) const {
        const auto& grid = rules.at("grid");
        const auto width = grid.at("w").get<double>();
        const auto height = grid.at("h").get<double>();
        const auto w = part.at("w").get<double>();
        const auto h = part.at("h").get<double>();
        const auto per_deck = std::max(std::floor(width / w) * std::floor(height / h),
                                       std::floor(width / h) * std::floor(height / w));
        return std::min(per_deck * rules.at("limits").at("maxDecks").get<double>(),
                        rules.at("limits").at("maxModuleId").get<double>() -
                            static_cast<double>(module_count));
    }

    Json cargo_inputs(double fraction) const {
        return {{"cargoUnits", (number("cargo") + number("hidden")) * fraction},
                {"cargoMassPerUnit", policy.at("cargoMassPerUnit")}};
    }

    Json jump_fuel_inputs(double charges) const {
        return {{"jumpFuelCharges", charges},
                {"jumpFuelMassPerCharge", policy.at("jumpFuelMassPerCharge")}};
    }

    bool load_witness(const Json& load_inputs, const auto& resolves) const {
        for (const auto fraction : {0.0, 0.5, 1.0}) {
            auto probe = load_inputs;
            const auto cargo = evaluate_formula(snapshot, "cargoMass", cargo_inputs(fraction));
            const auto jump_fuel = evaluate_formula(snapshot, "jumpFuelMass", jump_fuel_inputs(number("fuel") * fraction));
            if (!cargo.ok() || !jump_fuel.ok()) continue;
            probe["cargoMass"] = *cargo.value;
            probe["jumpFuelMass"] = *jump_fuel.value;
            probe["sublightFuelMass"] = number("sublightFuel") * fraction;
            probe["carriedLoadMass"] = (number("carriedCurrentMass") - number("carriedDryMass")) * fraction;
            const auto mass = loaded_mass(probe);
            if (mass && resolves(*mass, thrust, burn_rate)) return true;
        }
        return false;
    }

    bool mass_witness(const Json* load_inputs, bool vary_loads,
                      const auto& floors_may_resolve, const auto& resolves) const {
        if (vary_loads && load_inputs && load_witness(*load_inputs, resolves)) return true;
        const auto capacity = floor_capacity();
        // Check the stock-sized range directly before searching larger custom grids.
        const auto limit = static_cast<std::size_t>(std::min(capacity, static_cast<double>(design_probe_limit)));
        const auto current_floors = number("floorCount");
        const auto current_components = number("componentMass");
        const auto works = [&](double floors, double components, double candidate_thrust, double candidate_rate) {
            const auto mass = design_mass(floors, components, load_inputs);
            return mass && resolves(*mass, candidate_thrust, candidate_rate);
        };
        if (capacity > static_cast<double>(limit) &&
            works(capacity, current_components, thrust, burn_rate)) return true;
        if (std::ranges::any_of(std::views::iota(std::size_t{1}, limit + 1), [&](std::size_t floors) {
            return works(static_cast<double>(floors), current_components, thrust, burn_rate);
        })) return true;
        const auto& catalog = rules.at("parts");
        const auto per_part = 1 + limit / std::max(std::size_t{1}, catalog.size());
        if (std::ranges::any_of(catalog, [&](const Json& part) {
            const auto max_count = part_capacity(part);
            if (max_count < 1) return false;
            const auto footprint = part.at("w").get<double>() * part.at("h").get<double>();
            const auto first = std::max(current_floors, footprint);
            const auto part_mass = part.at("mass").get<double>();
            const auto part_thrust = part.value("thrustKN", 0.0);
            const auto part_rate = part.value("burnRate", 0.0);
            if (std::ranges::any_of(std::views::iota(std::size_t{0}, per_part), [&](std::size_t extra) {
                const auto floors = first + static_cast<double>(extra);
                return floors <= capacity &&
                    works(floors, current_components + part_mass, thrust + part_thrust, burn_rate + part_rate);
            })) return true;
            // Some rules only become computable with several fitted parts.
            const auto count_limit = static_cast<std::size_t>(std::min(max_count, static_cast<double>(per_part)));
            for (std::size_t count = 2; count <= count_limit; ++count) {
                const auto copies = static_cast<double>(count);
                const auto floors = std::max(current_floors, footprint * copies);
                if (works(floors, current_components + part_mass * copies,
                          thrust + part_thrust * copies, burn_rate + part_rate * copies)) return true;
            }
            return false;
        })) return true;
        // A witness can require a combination of distinct part types (for
        // example, enough mass from a cargo module and enough thrust from an
        // engine). Search bounded mixed pairs as well as repeated single types.
        for (auto first = catalog.begin(); first != catalog.end(); ++first) {
            const auto first_capacity = static_cast<std::size_t>(std::min(
                part_capacity(*first), static_cast<double>(per_part)));
            if (first_capacity == 0) continue;
            const auto first_footprint = first->at("w").get<double>() * first->at("h").get<double>();
            const auto first_mass = first->at("mass").get<double>();
            const auto first_thrust = first->value("thrustKN", 0.0);
            const auto first_rate = first->value("burnRate", 0.0);
            for (auto second = std::next(first); second != catalog.end(); ++second) {
                const auto second_capacity = static_cast<std::size_t>(std::min(
                    part_capacity(*second), static_cast<double>(per_part)));
                if (second_capacity == 0) continue;
                const auto second_footprint = second->at("w").get<double>() * second->at("h").get<double>();
                const auto second_mass = second->at("mass").get<double>();
                const auto second_thrust = second->value("thrustKN", 0.0);
                const auto second_rate = second->value("burnRate", 0.0);
                for (std::size_t a = 1; a <= first_capacity; ++a) {
                    for (std::size_t b = 1; b <= second_capacity && a + b <= per_part; ++b) {
                        const auto floors = std::max(current_floors,
                            first_footprint * static_cast<double>(a) +
                            second_footprint * static_cast<double>(b));
                        if (floors <= capacity && works(floors,
                            current_components + first_mass * static_cast<double>(a) +
                                second_mass * static_cast<double>(b),
                            thrust + first_thrust * static_cast<double>(a) +
                                second_thrust * static_cast<double>(b),
                            burn_rate + first_rate * static_cast<double>(a) +
                                second_rate * static_cast<double>(b))) return true;
                    }
                }
            }
        }
        // A rule may need three different part types before an unavailable
        // input becomes computable. Check the smallest mixed witness, which
        // also covers formulas whose threshold is reached by one of each.
        // Rules are user supplied, so bound the cubic heuristic to a small
        // catalog. The single and pair probes above still cover larger ones.
        if (per_part >= 3 && catalog.size() <= mixed_triple_catalog_limit) {
            for (auto first = catalog.begin(); first != catalog.end(); ++first) {
                if (part_capacity(*first) < 1) continue;
                const auto first_footprint = first->at("w").get<double>() * first->at("h").get<double>();
                const auto first_mass = first->at("mass").get<double>();
                const auto first_thrust = first->value("thrustKN", 0.0);
                const auto first_rate = first->value("burnRate", 0.0);
                for (auto second = std::next(first); second != catalog.end(); ++second) {
                    if (part_capacity(*second) < 1) continue;
                    const auto second_footprint = second->at("w").get<double>() * second->at("h").get<double>();
                    const auto second_mass = second->at("mass").get<double>();
                    const auto second_thrust = second->value("thrustKN", 0.0);
                    const auto second_rate = second->value("burnRate", 0.0);
                    for (auto third = std::next(second); third != catalog.end(); ++third) {
                        if (part_capacity(*third) < 1) continue;
                        const auto floors = std::max(current_floors,
                            first_footprint + second_footprint +
                            third->at("w").get<double>() * third->at("h").get<double>());
                        if (floors > capacity) continue;
                        if (works(floors,
                            current_components + first_mass + second_mass +
                                third->at("mass").get<double>(),
                            thrust + first_thrust + second_thrust +
                                third->value("thrustKN", 0.0),
                            burn_rate + first_rate + second_rate +
                                third->value("burnRate", 0.0))) return true;
                    }
                }
            }
        }
        // Custom formulas may depend on a combination of four distinct part
        // types. Probe the one-of-each witness while the catalog remains small
        // enough for this bounded quartic check.
        if (per_part >= 4 && catalog.size() <= mixed_triple_catalog_limit) {
            for (auto first = catalog.begin(); first != catalog.end(); ++first) {
                if (part_capacity(*first) < 1) continue;
                const auto first_footprint = first->at("w").get<double>() * first->at("h").get<double>();
                for (auto second = std::next(first); second != catalog.end(); ++second) {
                    if (part_capacity(*second) < 1) continue;
                    const auto second_footprint = second->at("w").get<double>() * second->at("h").get<double>();
                    for (auto third = std::next(second); third != catalog.end(); ++third) {
                        if (part_capacity(*third) < 1) continue;
                        const auto third_footprint = third->at("w").get<double>() * third->at("h").get<double>();
                        for (auto fourth = std::next(third); fourth != catalog.end(); ++fourth) {
                            if (part_capacity(*fourth) < 1) continue;
                            const auto floors = std::max(current_floors, first_footprint + second_footprint +
                                third_footprint + fourth->at("w").get<double>() * fourth->at("h").get<double>());
                            if (floors > capacity) continue;
                            const auto mass = current_components + first->at("mass").get<double>() +
                                second->at("mass").get<double>() + third->at("mass").get<double>() +
                                fourth->at("mass").get<double>();
                            const auto candidate_thrust = thrust + first->value("thrustKN", 0.0) +
                                second->value("thrustKN", 0.0) + third->value("thrustKN", 0.0) +
                                fourth->value("thrustKN", 0.0);
                            const auto candidate_rate = burn_rate + first->value("burnRate", 0.0) +
                                second->value("burnRate", 0.0) + third->value("burnRate", 0.0) +
                                fourth->value("burnRate", 0.0);
                            if (works(floors, mass, candidate_thrust, candidate_rate)) return true;
                        }
                    }
                }
            }
        }
        return search_counts({static_cast<double>(limit) + 1, previous_count(capacity)},
            floors_may_resolve, [&](double floors) {
                return works(floors, current_components, thrust, burn_rate);
            });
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

    bool engine_witness(const auto& may_resolve, const auto& resolves) const {
        for (const auto& part : rules.at("parts")) {
            if (part.value("system", std::string()) != "engine") continue;
            const auto rate = part.value("burnRate", 0.0);
            const auto capacity = part_capacity(part);
            if (rate <= 0 || capacity < 1) continue;
            const auto power = part.value("thrustKN", 0.0);
            if (resolves(rate, power)) return true;
            const auto counts_may_resolve = [&](FormulaRange counts) {
                // Nonnegative catalog values make both sums monotonic in the copy count.
                const auto rates = FormulaRange::finite(repeated_sum(rate, counts.lower),
                                                        repeated_sum(rate, counts.upper));
                const auto powers = FormulaRange::finite(repeated_sum(power, counts.lower),
                                                         repeated_sum(power, counts.upper));
                return rates && powers && may_resolve(*rates, *powers);
            };
            if (search_counts({2, capacity}, counts_may_resolve, [&](double copies) {
                return resolves(repeated_sum(rate, copies), repeated_sum(power, copies));
            })) return true;
        }
        return false;
    }

    bool formula_witness(std::string_view name, const Json& variables, const Json* load_inputs,
                         bool needs_design_input, bool needs_exhaust, const auto& evaluates) const {
        const auto input = unavailable_input(name);
        const auto may_evaluate = [&](const FormulaRanges& probe) {
            return bound_formula(rules.at("formulas").at(std::string(name)), probe).has_value();
        };
        const auto exhaust_at = [&](double rate, double candidate_thrust) -> std::optional<double> {
            if (rate <= 0) return std::nullopt;
            const auto exhaust = evaluate_formula(snapshot, "exhaustVelocity",
                {{"thrust", candidate_thrust}, {"burnRate", rate}});
            return exhaust.ok() ? exhaust.value : std::nullopt;
        };
        const auto with_exhaust = [&](Json probe, double rate, double candidate_thrust) {
            const auto exhaust = exhaust_at(rate, candidate_thrust);
            if (!exhaust) return false;
            probe["exhaustVelocity"] = *exhaust;
            return evaluates(probe);
        };
        const auto with_exhaust_bounds = [&](FormulaRanges probe, FormulaRange rates, FormulaRange powers) {
            const auto exhaust = bound_formula(rules.at("formulas").at("exhaustVelocity"),
                {{"burnRate", rates}, {"thrust", powers}});
            if (!exhaust) return false;
            probe.insert_or_assign("exhaustVelocity", *exhaust);
            return may_evaluate(probe);
        };
        if (!needs_design_input) {
            return engine_witness([&](FormulaRange rates, FormulaRange powers) {
                return with_exhaust_bounds(point_ranges(variables), rates, powers);
            }, [&](double rate, double candidate_thrust) {
                return with_exhaust(variables, rate, candidate_thrust);
            });
        }
        if (input == "burnRate") {
            return engine_witness([&](FormulaRange rates, FormulaRange powers) {
                auto probe = point_ranges(variables);
                probe.insert_or_assign("burnRate", rates);
                probe.insert_or_assign("thrust", powers);
                return may_evaluate(probe);
            }, [&](double rate, double candidate_thrust) {
                auto probe = variables;
                probe.at("burnRate") = rate;
                if (probe.contains("thrust")) probe.at("thrust") = candidate_thrust;
                return evaluates(probe);
            });
        }

        const bool delta_v = name == "deltaV";
        const auto start = delta_v ? variables.at("startMass").get<double>() : 0.0;
        const auto resolves = [&](double mass, double candidate_thrust, double candidate_rate) {
            if (mass <= 0) return false;
            auto probe = variables;
            probe.at(input) = mass;
            if (name == "acceleration") probe.at("thrust") = candidate_thrust;
            if (delta_v && start == 0) probe.at("startMass") = mass;
            if (!needs_exhaust) return evaluates(probe);
            return engine_witness([&](FormulaRange rates, FormulaRange powers) {
                return with_exhaust_bounds(point_ranges(probe), rates, powers);
            }, [&](double rate, double candidate_engine_thrust) {
                return with_exhaust(probe, rate, candidate_engine_thrust);
            });
        };
        // A positive start mass constrains end mass to the physical interval.
        if (start > 0) {
            if (!needs_exhaust) return resolves(start, thrust, burn_rate) || resolves(start / 2, thrust, burn_rate);
            return engine_witness([&](FormulaRange rates, FormulaRange powers) {
                auto probe = point_ranges(variables);
                probe.at("endMass") = {start / 2, start};
                return with_exhaust_bounds(std::move(probe), rates, powers);
            }, [&](double rate, double candidate_thrust) {
                return resolves(start, candidate_thrust, rate) || resolves(start / 2, candidate_thrust, rate);
            });
        }
        if (input == "mass" && resolves(number("currentMass"), thrust, burn_rate)) return true;
        const auto floors_may_resolve = [&](FormulaRange floors) {
            auto probe = point_ranges(variables);
            auto mass = design_mass_range(floors, load_inputs);
            if (!mass || mass->upper <= 0) return false;
            mass->lower = std::max(mass->lower, std::numeric_limits<double>::denorm_min());
            probe.at(std::string(input)) = *mass;
            if (delta_v) probe.at("startMass") = *mass;
            if (needs_exhaust) {
                return engine_witness([&](FormulaRange rates, FormulaRange powers) {
                    return with_exhaust_bounds(probe, rates, powers);
                }, [&](double rate, double candidate_engine_thrust) {
                    const auto exhaust = exhaust_at(rate, candidate_engine_thrust);
                    if (!exhaust) return false;
                    auto candidate = probe;
                    candidate.insert_or_assign("exhaustVelocity", FormulaRange::point(*exhaust));
                    return may_evaluate(candidate);
                });
            }
            return may_evaluate(probe);
        };
        return mass_witness(load_inputs, !delta_v, floors_may_resolve, resolves);
    }

    static Json metric(const std::optional<double>& value) {
        return value ? Json(*value) : Json("n/a");
    }

    std::optional<double> formula(std::string_view name, const Json& variables,
                                  const std::string& output_path, bool allow_unavailable = false,
                                  const Json* load_inputs = nullptr) {
        auto result = evaluate_formula(snapshot, name, variables);
        if (result.ok()) return *result.value;
        Json evaluations = Json::array();
        bool rejected = false;
        bool needs_design_input = false;
        bool needs_exhaust = false;
        std::vector<const Issue*> design_failures;
        const Issue* truncated = nullptr;
        for (auto& issue : result.issues) {
            if (issue.code == "issues_truncated") { truncated = &issue; continue; }
            if (allow_unavailable && design_failure(issue, name, variables)) {
                design_failures.push_back(&issue);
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
        // A witness must resolve the entire expression with one consistent
        // set of inputs. An enclosing operation can still be invalid.
        std::optional<Issue> enclosing_failure;
        const auto evaluates = [&](const Json& probe) {
            auto trial = evaluate_formula(snapshot, name, probe);
            if (trial.ok()) {
                // A previous probe may have reached the enclosing operation
                // with invalid operands. A later complete witness resolves
                // the formula, so that earlier failure is no longer relevant.
                enclosing_failure.reset();
                return true;
            }
            if (!enclosing_failure) {
                for (auto& issue : trial.issues) {
                    if (issue.code != "formula_error") continue;
                    if (std::ranges::any_of(design_failures, [&](const Issue* failure) {
                        return failure->path.size() > issue.path.size() &&
                            failure->path.starts_with(issue.path) && failure->path[issue.path.size()] == '/';
                    })) {
                        enclosing_failure = std::move(issue);
                        break;
                    }
                }
            }
            return false;
        };
        try {
            // This search is deliberately bounded and heuristic. A miss (or
            // an exhausted search budget) cannot prove that no legal witness
            // exists, so it must not turn a design-dependent undefined stat
            // into a formula error.
            (void)formula_witness(name, variables, load_inputs, needs_design_input, needs_exhaust, evaluates);
        } catch (const WitnessSearchLimitReached&) {
            // An incomplete search cannot prove that the design stat is unavailable.
        }
        if (enclosing_failure) {
            enclosing_failure->details["outputPath"] = output_path;
            add_issue(issues, std::move(*enclosing_failure));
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
        const auto acceleration = formula("acceleration", {{"thrust", thrust}, {"mass", mass}}, path + "/acceleration", true, &load_inputs);
        result["acceleration"] = metric(acceleration);
        const auto range = formula("range", {{"rating", totals.at("rating")}, {"massReference", policy.at("massReference")},
            {"mass", mass}}, path + "/range", true, &load_inputs);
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
        const Json delta_load_inputs = {{"dryMass", totals.at("dryMass")},
            {"cargoMass", current.at("cargoMass")}, {"jumpFuelMass", current.at("jumpFuelMass")},
            {"sublightFuelMass", 0}, {"carriedLoadMass", current.at("carriedLoadMass")}};
        const auto delta_v = formula("deltaV", delta_variables, "/performance/sublight/deltaV", true, &delta_load_inputs);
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
