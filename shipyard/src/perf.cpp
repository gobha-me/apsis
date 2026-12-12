#include <apsis/shipyard/perf.hpp>
#include "internal.hpp"
#include "perf_calculation.hpp"
#include "validator_internal.hpp"

#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace apsis::shipyard {
namespace {
Json envelope(const RulesSnapshot& rules, std::vector<Issue> issues, Json data) {
    sort_issues(issues);
    const bool pass = !detail::has_validation_failures(issues);
    return {{"schema", "apsis-shipyard-result-v1"}, {"operation", "perf"},
        {"status", pass ? "PASS" : "FAIL"}, {"pass", pass},
        {"rulesVersion", rules.version()}, {"rulesSha256", rules.sha256()},
        {"issues", std::move(issues)}, {"data", std::move(data)}};
}
} // namespace

Json blank_blueprint(const RulesSnapshot& rules, BlankType type) {
    const auto& active = rules.data();
    const auto& defaults = active.at("defaults");
    constexpr std::size_t max_generated_decks = 4096;
    constexpr std::size_t max_deck_name_bytes = 8 * 1024 * 1024;
    const auto deck_count = active.at("limits").at("minDecks").get<std::uint64_t>();
    const auto& deck_name = defaults.at("deckName").get_ref<const std::string&>();
    const auto longest_name_bytes = deck_name.size() + 1 + std::to_string(deck_count).size();
    if (deck_count > max_generated_decks || longest_name_bytes > max_deck_name_bytes / deck_count) {
        throw std::length_error("Blank blueprint exceeds the operational deck allocation limit.");
    }
    Json decks = Json::array();
    for (std::size_t d = 0; d < deck_count; ++d) {
        decks.push_back({{"name", deck_name + " " + std::to_string(d + 1)},
                         {"floors", Json::object()}, {"modules", Json::array()}});
    }
    return {{"schema", active.at("schemaIds").at("blueprint")},
        {"name", detail::normalize_design_name(defaults.at(
            type == BlankType::station ? "stationName" : "shipName").get_ref<const std::string&>())},
        {"buildType", type == BlankType::station ? "station" : "ship"},
        {"budget", defaults.at("budget")}, {"loads", defaults.at("loads")},
        {"decks", std::move(decks)}, {"nextId", 1}, {"migrationNotes", Json::array()}};
}

Json perf(std::string_view bytes, const RulesSnapshot& rules,
          const SchemaSet& schemas, LoadFractions loads, InputLimits limits) {
    Json overrides = Json::object();
    std::vector<Issue> issues;
    const auto override_load = [&](const char* key, const std::optional<double>& value) {
        if (!value) return;
        if (!std::isfinite(*value) || *value < 0 || *value > 1) {
            detail::add_issue(issues, detail::error("invalid_load", "Load fractions must be finite and between zero and one.",
                                           std::string("/loads/") + key));
        } else overrides[key] = *value;
    };
    override_load("cargo", loads.cargo);
    override_load("jumpFuel", loads.jumpFuel);
    override_load("sublightFuel", loads.sublightFuel);
    if (detail::has_validation_failures(issues)) return envelope(rules, std::move(issues), nullptr);

    detail::CarriedTotals carried_totals;
    auto imported = detail::import_for_validation(bytes, rules, schemas, limits, overrides, &carried_totals);
    if (!imported.ok()) return envelope(rules, std::move(imported.issues), nullptr);
    auto definition = std::move(imported.value->definition);
    issues = std::move(imported.issues);
    auto structure = detail::inspect_structure(definition.at("blueprint"), rules);
    const bool structural_pass = !detail::has_validation_failures(structure.issues);
    const auto append = [&](const std::vector<Issue>& additions) {
        const Issue* terminal = nullptr;
        for (const auto& issue : additions) {
            if (detail::terminal_structure_issue(issue)) terminal = &issue;
            else detail::add_issue(issues, issue);
        }
        if (terminal) {
            detail::append_terminal_structure_issue(issues, *terminal);
            throw detail::IssueLimitReached{};
        }
    };
    Result<Json> calculated;
    try {
        append(structure.issues);
        calculated = detail::calculate_performance(definition.at("blueprint"), definition.at("derived"),
            rules, carried_totals);
        append(calculated.issues);
    } catch (const detail::IssueLimitReached&) {
        return envelope(rules, std::move(issues), nullptr);
    }
    if (!calculated.ok()) return envelope(rules, std::move(issues), nullptr);
    auto performance = std::move(*calculated.value);
    const bool ready = !detail::has_validation_failures(issues);
    const double jump_margin = performance.at("power").at("marginJump");
    const auto& jump = performance.at("jump");
    const bool jump_ready = ready && !jump.at("driveCosts").empty() &&
        performance.at("rating").get<double>() > 0 &&
        jump.at("currentJumps").get<double>() >= 1 &&
        detail::has_jump_fuel(jump.at("current"), rules) &&
        (jump_margin >= -rules.data().at("numeric").at("epsilon").get<double>());
    sort_issues(issues);
    definition["derived"]["performance"] = performance;
    definition["validation"] = {{"ready", ready}, {"jumpReady", jump_ready}, {"issues", issues}};
    const auto& migration = imported.value->migration;
    Json data = {{"definition", std::move(definition)}, {"performance", std::move(performance)},
        {"structuralPass", structural_pass}, {"ready", ready}, {"jumpReady", jump_ready},
        {"migration", {{"sourceVersion", migration.sourceVersion}, {"targetVersion", migration.targetVersion},
            {"rulesIdentityChanged", migration.rulesIdentityChanged}, {"changes", migration.changes}}}};
    return envelope(rules, std::move(issues), std::move(data));
}
} // namespace apsis::shipyard
