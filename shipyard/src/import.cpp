#include "internal.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <utility>

namespace apsis::shipyard {
namespace {
using detail::error;
using detail::pointer_token;

constexpr std::string_view identity_note =
    "Imported rule identity differed; active v4 rules were applied and direct totals recomputed.";

bool includes(const Json& values, const Json& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

std::string at(std::string_view path, std::string_view token) {
    return std::string(path) + "/" + pointer_token(token);
}

bool has_errors(const std::vector<Issue>& issues) {
    return std::any_of(issues.begin(), issues.end(), [](const Issue& issue) {
        return issue.severity == "error";
    });
}

struct FormulaFailure {};

int source_version(std::string_view schema) {
    if (schema == "apsis-shipyard-v4" || schema == "apsis-ship-definition-v4") return 4;
    if (schema == "apsis-shipyard-v3" || schema == "apsis-ship-definition-v3") return 3;
    if (schema == "apsis-shipyard-v2" || schema == "apsis-ship-definition-v2") return 2;
    if (schema == "apsis-shipyard-v1" || schema == "apsis-ship-definition-v1") return 1;
    return 0;
}

struct Importer {
    const RulesSnapshot& snapshot;
    const Json& rules;
    detail::CarriedTotals* performance_totals;
    std::vector<Issue> issues;
    MigrationReport report;
    std::map<std::string, const Json*, std::less<>> parts;

    Importer(const RulesSnapshot& active, detail::CarriedTotals* totals)
        : snapshot(active), rules(active.data()), performance_totals(totals) {
        for (const auto& part : rules.at("parts")) {
            parts.emplace(part.at("id").get<std::string>(), &part);
        }
    }

    void change(std::string text) {
        if (std::find(report.changes.begin(), report.changes.end(), text) == report.changes.end()) {
            report.changes.push_back(std::move(text));
        }
    }

    void check_text(const Json& value, const Json& maximum, const std::string& path,
                    bool blueprint_name = false) {
        const auto& text = value.get_ref<const std::string&>();
        const auto length = blueprint_name ? detail::grapheme_count(text) : detail::character_count(text);
        if (length > maximum.get<std::size_t>()) {
            detail::add_issue(issues, error("field_limit", "Text exceeds the active rules character limit.", path));
        }
        if (std::any_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; })) {
            detail::add_issue(issues, error("invalid_text", "Control characters are not allowed in labels or notes.", path));
        }
    }

    bool note_fits(std::string_view note) const {
        return detail::character_count(note) <= rules.at("limits").at("maxNoteLength").get<std::size_t>();
    }

    bool has_retained_note(const Json& blueprint, std::string_view note, std::size_t pending = 0) const {
        const auto& notes = blueprint.at("migrationNotes");
        const auto maximum = rules.at("limits").at("maxMigrationNotes").get<std::size_t>();
        const auto total = notes.size() + pending;
        // On overflow, one slot belongs to the notice and only the suffix will survive.
        const auto keep = total > maximum ? maximum - 1 : total;
        const auto dropped = std::min(notes.size(), total - keep);
        const auto first_retained = notes.begin() + static_cast<Json::difference_type>(dropped);
        return std::find(first_retained, notes.end(), Json(note)) != notes.end();
    }

    void add_note(Json& blueprint, std::string_view note, const std::string& path, std::size_t pending = 0) {
        if (has_retained_note(blueprint, note, pending)) return;
        auto& notes = blueprint.at("migrationNotes");
        if (note_fits(note)) {
            notes.push_back(note);
            return;
        }
        detail::add_issue(issues, {"migration_note_limit", "warning",
                          "A generated migration note exceeds the active text limit; changes remain in the migration report.",
                          at(path, "migrationNotes"), Json::object()});
    }

    void retain_notes(Json& blueprint, const std::string& path) {
        auto& notes = blueprint.at("migrationNotes");
        const auto maximum = rules.at("limits").at("maxMigrationNotes").get<std::size_t>();
        const std::size_t markers = blueprint.contains("migrationNotesDropped") ? 1 : 0;
        const auto real_count = notes.size() - markers;
        if (markers != 0 || real_count > maximum) {
            // Rules require a positive cap: reserve one bounded slot for history.
            const auto keep = std::min(real_count, maximum - 1);
            constexpr std::string_view full_notice = "Older migration notes were dropped.";
            const auto marker = detail::character_count(full_notice) <=
                rules.at("limits").at("maxNoteLength").get<std::size_t>() ? full_notice : "\xe2\x80\xa6";
            Json retained = Json::array({std::string(marker)});
            retained.insert(retained.end(), notes.end() - static_cast<Json::difference_type>(keep), notes.end());
            if (retained != notes) {
                const auto dropped = real_count - keep;
                notes = std::move(retained);
                blueprint["migrationNotesDropped"] = true;
                change(at(path, "migrationNotes") + ": retained newest notes and one dropped-history notice");
                detail::add_issue(issues, {"migration_note_limit", "warning",
                    "Older migration notes were dropped; the newest notes and one notice were retained.",
                    at(path, "migrationNotes"), {{"limit", maximum}, {"dropped", dropped}, {"retained", keep}}});
            }
        }
        for (auto& [deck_index, deck] : blueprint.at("decks").items()) {
            for (auto& [module_index, module] : deck.at("modules").items()) {
                if (module.contains("craft") && !module.at("craft").is_null()) {
                    const auto child = at(at(at(at(at(path, "decks"), deck_index), "modules"), module_index), "craft");
                    retain_notes(module.at("craft"), child);
                }
            }
        }
    }

    // Normalize schema/default metadata and design names, never geometry, deck labels or IDs.
    void normalize(Json& blueprint, std::size_t depth, const std::string& path, int version) {
        if (depth > rules.at("limits").at("maxCarryDepth").get<std::size_t>()) {
            detail::add_issue(issues, error("carry_depth", "Carried craft nesting exceeds the active rules limit.", path));
            return;
        }
        if (version == 3) {
            blueprint["schema"] = rules.at("schemaIds").at("blueprint");
            change(path + "/schema: apsis-shipyard-v3 -> apsis-shipyard-v4");
            if (!blueprint.contains("buildType")) {
                blueprint["buildType"] = rules.at("defaults").at("buildType");
                change(path + "/buildType: supplied the active rules default");
            }
            if (!blueprint.contains("loads")) {
                blueprint["loads"] = Json::object();
                change(path + "/loads: supplied the active rules defaults");
            }
            for (auto it = rules.at("defaults").at("loads").begin();
                 it != rules.at("defaults").at("loads").end(); ++it) {
                if (!blueprint.at("loads").contains(it.key())) {
                    blueprint["loads"][it.key()] = it.value();
                    change(path + "/loads/" + it.key() + ": supplied the active rules default");
                }
            }
            if (!blueprint.contains("migrationNotes")) {
                blueprint["migrationNotes"] = Json::array();
                change(path + "/migrationNotes: supplied an empty note list");
            }
        }
        const auto& limits = rules.at("limits");
        auto& name = blueprint.at("name");
        auto normalized = detail::normalize_design_name(name.get_ref<const std::string&>());
        if (name != normalized) {
            name = std::move(normalized);
            change(at(path, "name") + ": normalized design name");
        }
        check_text(name, rules.at("technicalLimits").at("maxBlueprintNameCharacters"),
                   at(path, "name"), true);
        if (blueprint.at("budget").get<double>() > rules.at("technicalLimits").at("maxBudgetInputCr").get<double>()) {
            detail::add_issue(issues, error("field_limit", "Budget input exceeds the active technical sanity limit.", at(path, "budget")));
        }
        if (!includes(rules.at("buildTypes"), blueprint.at("buildType"))) {
            detail::add_issue(issues, error("invalid_build_type", "Build type is not defined by the active rules.", at(path, "buildType")));
        }
        for (auto it = blueprint.at("loads").begin(); it != blueprint.at("loads").end(); ++it) {
            if (!rules.at("defaults").at("loads").contains(it.key()) || it.value().get<double>() < 0 ||
                it.value().get<double>() > 1) {
                detail::add_issue(issues, error("invalid_load", "Load fractions must be between zero and one.", at(at(path, "loads"), it.key())));
            }
        }
        const auto& notes = blueprint.at("migrationNotes");
        // The v4 schema requires a leading notice when the provenance flag is set.
        // Validate every ordinary note, including those later discarded.
        const std::size_t first_ordinary = blueprint.contains("migrationNotesDropped") ? 1 : 0;
        for (std::size_t i = first_ordinary; i < notes.size(); ++i) {
            check_text(notes[i], limits.at("maxNoteLength"), at(at(path, "migrationNotes"), std::to_string(i)));
        }
        const auto deck_count = blueprint.at("decks").size();
        if (deck_count < limits.at("minDecks").get<std::size_t>() ||
            deck_count > limits.at("maxDecks").get<std::size_t>()) {
            detail::add_issue(issues, error("deck_limit", "Deck count exceeds the active rules limits.", at(path, "decks")));
        }
        check_holds(blueprint, path);
        const auto width = rules.at("grid").at("w").get<std::uint64_t>();
        const auto height = rules.at("grid").at("h").get<std::uint64_t>();
        const auto max_id = limits.at("maxModuleId").get<std::uint64_t>();
        std::set<std::uint64_t> ids;
        std::uint64_t greatest_id = 0;
        for (std::size_t d = 0; d < deck_count; ++d) {
            auto& deck = blueprint["decks"][d];
            const auto deck_path = at(at(path, "decks"), std::to_string(d));
            check_text(deck.at("name"), limits.at("maxDeckName"), at(deck_path, "name"));
            if (deck.at("floors").size() > width * height || deck.at("modules").size() > width * height) {
                detail::add_issue(issues, error("grid_capacity", "Floor or module count exceeds the active grid capacity.", deck_path));
            }
            for (auto it = deck.at("floors").begin(); it != deck.at("floors").end(); ++it) {
                const auto comma = it.key().find(',');
                std::uint64_t x = 0, y = 0;
                const auto* first = it.key().data();
                const auto* last = first + it.key().size();
                const auto rx = std::from_chars(first, first + comma, x);
                const auto ry = std::from_chars(first + comma + 1, last, y);
                if (rx.ec != std::errc{} || ry.ec != std::errc{} || rx.ptr != first + comma ||
                    ry.ptr != last || x >= width || y >= height) {
                    detail::add_issue(issues, error("invalid_coordinate", "Floor coordinate is outside the active build grid.",
                                           at(at(deck_path, "floors"), it.key())));
                }
            }
            for (std::size_t m = 0; m < deck.at("modules").size(); ++m) {
                auto& module = deck["modules"][m];
                const auto module_path = at(at(deck_path, "modules"), std::to_string(m));
                const bool id_in_range = module.at("id").get<double>() <= static_cast<double>(max_id);
                const auto id = id_in_range ? module.at("id").get<std::uint64_t>() : 0;
                if (!id_in_range || !ids.insert(id).second) {
                    detail::add_issue(issues, error("invalid_id", "Module ID is duplicate or exceeds the active rules limit.", at(module_path, "id")));
                }
                greatest_id = std::max(greatest_id, id);
                for (const auto* axis : {"x", "y"}) {
                    if (module.at(axis).get<double>() >= static_cast<double>(axis[0] == 'x' ? width : height)) {
                        detail::add_issue(issues, error("invalid_coordinate", "Module coordinate is outside the active build grid.", at(module_path, axis)));
                    }
                }
                if (module.at("r").get<double>() >= static_cast<double>(rules.at("rotations").size())) {
                    detail::add_issue(issues, error("invalid_rotation", "Module rotation is not defined by the active rules.", at(module_path, "r")));
                }
                const auto part = parts.find(module.at("type").get<std::string>());
                if (part == parts.end()) {
                    detail::add_issue(issues, error("invalid_part_type", "Module type is not defined by the active rules.", at(module_path, "type")));
                    continue;
                }
                if (module.contains("interface")) {
                    if (!part->second->contains("docking") ||
                        !includes(rules.at("docking").at("interfaces"), module.at("interface"))) {
                        detail::add_issue(issues, error("invalid_interface", "Module has no compatible interface in the active rules.", at(module_path, "interface")));
                    }
                }
                if (module.contains("craft")) {
                    if (!part->second->contains("carrier")) {
                        detail::add_issue(issues, error("invalid_carrier", "Only a carrier part can contain a craft field.", at(module_path, "craft")));
                    } else if (!module.at("craft").is_null()) {
                        if (depth >= limits.at("maxCarryDepth").get<std::size_t>()) {
                            detail::add_issue(issues, error("carry_depth", "Carried craft nesting exceeds the active rules limit.", at(module_path, "craft")));
                            continue;
                        }
                        normalize(module["craft"], depth + 1, at(module_path, "craft"), version);
                        if (!includes(rules.at("carrier").at("allowedBuildTypes"), module.at("craft").at("buildType"))) {
                            detail::add_issue(issues, error("invalid_carried_build_type", "Carried build type is not allowed by the active rules.", at(at(module_path, "craft"), "buildType")));
                        }
                    }
                }
            }
        }
        const auto next_id = blueprint.at("nextId").get<double>();
        if (next_id > static_cast<double>(max_id + 1) || next_id <= static_cast<double>(greatest_id)) {
            detail::add_issue(issues, error("invalid_next_id", "Next module ID must exceed all existing IDs and stay within the active rules limit.", at(path, "nextId")));
        }
        if (version == 3) {
            constexpr std::string_view note = "Migrated apsis-shipyard-v3 to apsis-shipyard-v4. Kept the existing geometry, IDs, budget and loads. Normalized design names.";
            // If the conversion note is reused, only a new root identity note can move the suffix.
            const std::size_t pending = depth == 0 && note_fits(identity_note) &&
                !has_retained_note(blueprint, identity_note) ? 1 : 0;
            add_note(blueprint, note, path, pending);
        }
    }

    void add_total_issue(Issue issue, const std::string& blueprint_path) {
        if (blueprint_path != "/blueprint") issue.details["childBlueprintPath"] = blueprint_path;
        detail::add_issue(issues, std::move(issue));
    }

    double formula(std::string_view name, const Json& variables, const std::string& blueprint_path) {
        auto result = detail::evaluate_formula(snapshot, name, variables);
        Issue* truncated = nullptr;
        for (auto& issue : result.issues) {
            if (issue.code == "issues_truncated") truncated = &issue;
            else add_total_issue(std::move(issue), blueprint_path);
        }
        if (truncated) {
            detail::add_issue(issues, std::move(*truncated));
            throw detail::IssueLimitReached{};
        }
        if (!result.value) throw FormulaFailure{};
        return *result.value;
    }

    Json totals(const Json& blueprint, const std::string& path = "/blueprint") try {
        Json values = Json::object();
        for (const auto* key : {"cost", "mass", "dryMass", "currentMass", "structureMass", "componentMass", "space",
                                "floorCount", "widthM", "lengthM", "areaM2", "cargo", "hidden", "fuel", "sublightFuel",
                                "rating", "shield", "weapon", "crewCapacity", "passengers", "service", "lifeReserve",
                                "berthCount", "shuttleCount", "carriedMass", "carriedCurrentMass", "carriedDryMass",
                                "carriedCost", "powerUse", "powerSupply"}) values[key] = 0;
        values["deckCount"] = blueprint.at("decks").size();
        values["carriedCraft"] = Json::array();
        const auto number = [&values](std::string_view key) { return values.at(std::string(key)).get<double>(); };
        const auto add = [&values, &number](const std::string& key, double amount) { values[key] = number(key) + amount; };
        bool no_modules = true, has_engine = false;
        double burn_rate = 0;
        std::uint64_t min_x = rules.at("grid").at("w"), min_y = rules.at("grid").at("h"), max_x = 0, max_y = 0;
        bool has_geometry = false;
        for (std::size_t d = 0; d < blueprint.at("decks").size(); ++d) {
            const auto& deck = blueprint.at("decks")[d];
            add("floorCount", static_cast<double>(deck.at("floors").size()));
            for (auto it = deck.at("floors").begin(); it != deck.at("floors").end(); ++it) {
                const auto comma = it.key().find(',');
                std::uint64_t x = 0, y = 0;
                const auto* start = it.key().data();
                std::from_chars(start, start + comma, x);
                std::from_chars(start + comma + 1, start + it.key().size(), y);
                has_geometry = true;
                min_x = std::min(min_x, x); min_y = std::min(min_y, y);
                max_x = std::max(max_x, x); max_y = std::max(max_y, y);
            }
            for (std::size_t m = 0; m < deck.at("modules").size(); ++m) {
                const auto& module = deck.at("modules")[m];
                const auto& part = *parts.at(module.at("type").get<std::string>());
                no_modules = false;
                has_engine = has_engine || part.value("system", std::string()) == "engine";
                burn_rate += part.value("burnRate", 0.0);
                add("cost", part.at("cost").get<double>());
                add("componentMass", part.at("mass").get<double>());
                add("space", part.at("space").get<double>());
                add("powerSupply", part.value("generation", 0.0));
                add("powerUse", part.at("powerModes").at("cruise").get<double>());
                add("sublightFuel", part.value("sublightCapacity", 0.0));
                if (part.contains("effect")) {
                    for (auto it = part.at("effect").begin(); it != part.at("effect").end(); ++it) add(it.key(), it.value().get<double>());
                }
                if (part.contains("carrier")) {
                    add("berthCount", 1);
                    if (module.contains("craft") && !module.at("craft").is_null()) {
                        const auto child_path = at(at(at(at(at(path, "decks"), std::to_string(d)), "modules"), std::to_string(m)), "craft");
                        auto child = totals(module.at("craft"), child_path);
                        add("shuttleCount", 1);
                        for (const auto* key : {"carriedMass", "carriedDryMass", "componentMass"}) add(key, child.at("dryMass"));
                        add("carriedCurrentMass", child.at("currentMass"));
                        add("carriedCost", child.at("cost"));
                        add("cost", child.at("cost"));
                        add("passengers", child.at("passengers"));
                        values["carriedCraft"].push_back({{"id", module.at("id")}, {"deck", d}, {"name", module.at("craft").at("name")},
                            {"mass", child.at("dryMass")}, {"dryMass", child.at("dryMass")}, {"currentMass", child.at("currentMass")},
                            {"cost", child.at("cost")}, {"widthM", child.at("widthM")}, {"lengthM", child.at("lengthM")}});
                        if (performance_totals) performance_totals->emplace(child_path, std::move(child));
                    }
                }
            }
        }
        if (const auto holds = blueprint.find("holds"); holds != blueprint.end()) {
            for (const auto& hold : *holds) {
                const auto x = hold.at("x").get<std::uint64_t>();
                const auto y = hold.at("y").get<std::uint64_t>();
                has_geometry = true;
                min_x = std::min(min_x, x); min_y = std::min(min_y, y);
                max_x = std::max(max_x, x + hold.at("w").get<std::uint64_t>() - 1);
                max_y = std::max(max_y, y + hold.at("h").get<std::uint64_t>() - 1);
            }
        }
        add("cost", number("floorCount") * rules.at("floor").at("cost").get<double>());
        values["structureMass"] = round_computed(formula("structureMass", {{"floorCount", values.at("floorCount")}, {"floorMass", rules.at("floor").at("mass")}}, path), snapshot);
        for (const auto* key : {"componentMass", "carriedMass", "carriedCurrentMass", "carriedDryMass"}) values[key] = round_computed(number(key), snapshot);
        values["dryMass"] = round_computed(formula("dryMass", values, path), snapshot);
        values["mass"] = values.at("dryMass");
        const auto& loads = blueprint.at("loads");
        const auto& performance = rules.at("performance");
        const auto cargo_mass = formula("cargoMass", {{"cargoUnits", (number("cargo") + number("hidden")) * loads.at("cargo").get<double>()},
                                                        {"cargoMassPerUnit", performance.at("cargoMassPerUnit")}}, path);
        const auto jump_mass = formula("jumpFuelMass", {{"jumpFuelCharges", number("fuel") * loads.at("jumpFuel").get<double>()},
                                                         {"jumpFuelMassPerCharge", performance.at("jumpFuelMassPerCharge")}}, path);
        values["currentMass"] = round_computed(formula("loadedMass", {{"dryMass", values.at("dryMass")}, {"cargoMass", cargo_mass},
            {"jumpFuelMass", jump_mass}, {"sublightFuelMass", number("sublightFuel") * loads.at("sublightFuel").get<double>()},
            {"carriedLoadMass", number("carriedCurrentMass") - number("carriedDryMass")}}, path), snapshot);
        const auto cell_size = rules.at("cellSizeM").get<double>();
        values["areaM2"] = number("floorCount") * cell_size * cell_size;
        if (has_geometry) {
            values["widthM"] = static_cast<double>(max_x - min_x + 1) * cell_size;
            values["lengthM"] = static_cast<double>(max_y - min_y + 1) * cell_size;
        }
        for (auto it = values.begin(); it != values.end(); ++it) {
            if (it.value().is_number() && !std::isfinite(it.value().get<double>())) {
                add_total_issue(error("nonfinite_total", "A direct total is not finite.", at("/derived", it.key())), path);
            }
        }
        if (performance_totals) return values;
        Json pending = Json::array();
        if (no_modules && number("floorCount") == 0 && number("dryMass") == 0 && number("currentMass") == 0) {
            for (const auto* formula_name : {"acceleration", "range"}) {
                pending.push_back({{"formula", formula_name}, {"operand", "mass"}});
            }
            pending.push_back({{"formula", "deltaV"}, {"operand", "endMass"}});
            pending.push_back({{"formula", "deltaV"}, {"operand", "ln(0)"}});
            pending.push_back({{"formula", "fuelToDryMassRatio"}, {"operand", "dryMass"}});
        }
        if (!has_engine && burn_rate == 0) {
            for (const auto* scenario : {"full", "current"}) {
                pending.push_back({{"formula", "burnSeconds"}, {"scenario", scenario}, {"operand", "burnRate"}});
            }
            pending.push_back({{"formula", "exhaustVelocity"}, {"operand", "burnRate"}});
        }
        if (!pending.empty()) {
            detail::add_issue(issues, {"pending_F20", "warning", "pending F20: excluded formula results await Luna and remain unset.",
                              path, {{"finding", "F20"}, {"issue", 51}, {"evaluations", std::move(pending)}}});
        }
        return values;
    } catch (const std::invalid_argument&) {
        add_total_issue(error("nonfinite_total", "A direct total cannot be rounded to a finite value.", "/derived"), path);
        throw FormulaFailure{};
    } catch (const std::overflow_error&) {
        add_total_issue(error("nonfinite_total", "A direct total exceeds the numeric rounding range.", "/derived"), path);
        throw FormulaFailure{};
    }

    void check_holds(const Json& blueprint, const std::string& path) {
        const auto records = blueprint.find("holds");
        if (records == blueprint.end()) return;
        const auto gw = rules.at("grid").at("w").get<std::uint64_t>();
        const auto gh = rules.at("grid").at("h").get<std::uint64_t>();
        const auto decks = blueprint.at("decks").size();
        const auto minimum = rules.value("holds", Json{{"minDecks", 2}}).at("minDecks").get<std::uint64_t>();
        for (std::size_t i = 0; i < records->size(); ++i) {
            const auto& hold = records->at(i);
            const auto location = at(at(path, "holds"), std::to_string(i));
            const auto x = hold.at("x").get<std::uint64_t>();
            const auto y = hold.at("y").get<std::uint64_t>();
            const auto w = hold.at("w").get<std::uint64_t>();
            const auto h = hold.at("h").get<std::uint64_t>();
            if (w > gw || x > gw - w || h > gh || y > gh - h) {
                detail::add_issue(issues, {"hold_bounds", "error",
                    "Hold rectangle exceeds the active grid.", location,
                    {{"gridWidth", gw}, {"gridHeight", gh}}});
            }
            const auto first = hold.at("firstDeck").get<std::uint64_t>();
            const auto last = hold.at("lastDeck").get<std::uint64_t>();
            const auto steps = minimum - 1;
            if (last < steps || first > last - steps || last >= decks) {
                detail::add_issue(issues, {"hold_span", "error",
                    "Hold span must cover at least the rule-defined minimum and remain inside this design.", location,
                    {{"firstDeck", first}, {"lastDeck", last}, {"minimum", minimum}, {"deckCount", decks}}});
            }
        }
    }
};

void check_hold_integer_tokens(const Json& blueprint, const detail::RoundedFractions& rounded_fractions,
                               const std::string& path, std::vector<Issue>& issues) {
    if (const auto holds = blueprint.find("holds"); holds != blueprint.end()) {
        for (std::size_t i = 0; i < holds->size(); ++i) {
            for (const auto& [field, value] : holds->at(i).items()) {
                if (std::binary_search(rounded_fractions.begin(), rounded_fractions.end(),
                                       &value, std::less<const Json*>{})) {
                    detail::add_issue(issues, error("schema_error", "Hold fields must be mathematical integers.",
                        at(at(at(path, "holds"), std::to_string(i)), field)));
                }
            }
        }
    }
    const auto& decks = blueprint.at("decks");
    for (std::size_t d = 0; d < decks.size(); ++d) {
        const auto& modules = decks.at(d).at("modules");
        for (std::size_t m = 0; m < modules.size(); ++m) {
            const auto craft = modules.at(m).find("craft");
            if (craft != modules.at(m).end() && !craft->is_null()) {
                const auto module_path = at(at(at(at(path, "decks"), std::to_string(d)), "modules"),
                                            std::to_string(m));
                check_hold_integer_tokens(*craft, rounded_fractions, at(module_path, "craft"), issues);
            }
        }
    }
}
} // namespace

Result<ImportedDefinition> detail::import_parsed_definition(const Json& input,
    const RulesSnapshot& rules, const SchemaSet& schemas,
    const RoundedFractions& rounded_fractions, const Json& load_overrides,
    CarriedTotals* performance_totals) {
    if (!input.is_object() || !input.contains("schema") || !input.at("schema").is_string()) {
        return {std::nullopt, {error("unsupported_schema", "An explicit supported blueprint or definition schema is required.", "/schema")}};
    }
    const auto schema = input.at("schema").get<std::string>();
    const auto version = source_version(schema);
    if (version == 1 || version == 2) {
        return {std::nullopt, {error("unsupported_version", "Versions 1 and 2 are not supported by this adapter; provide a v3 or v4 export.", "/schema")}};
    }
    if (version == 0) return {std::nullopt, {error("unsupported_schema", "Expected an apsis-shipyard-v3/v4 blueprint or apsis-ship-definition-v3/v4 wrapper.", "/schema")}};
    auto shape_issues = schemas.validate(input, schema);
    if (!shape_issues.empty()) return {std::nullopt, std::move(shape_issues)};
    const bool wrapped = schema == "apsis-ship-definition-v3" || schema == "apsis-ship-definition-v4";
    Importer importer(rules, performance_totals);
    try {
        importer.report.sourceVersion = version;
        const auto blueprint_path = wrapped ? std::string("/blueprint") : std::string();
        const auto& source = wrapped ? input.at("blueprint") : input;
        if (!rounded_fractions.empty()) {
            check_hold_integer_tokens(source, rounded_fractions, blueprint_path, importer.issues);
            if (!importer.issues.empty()) {
                sort_issues(importer.issues);
                return {std::nullopt, std::move(importer.issues)};
            }
        }
        Json blueprint = source;
        importer.normalize(blueprint, 0, blueprint_path, version);
        importer.report.rulesIdentityChanged = version == 3 || (wrapped &&
            (input.at("rulesVersion") != rules.version() || input.at("rulesSha256") != rules.sha256() || input.at("rules") != rules.data()));
        if (importer.report.rulesIdentityChanged) {
            importer.change("Applied active v4 rules " + rules.sha256() + "; imported caches and rules were not used as authority.");
            if (!has_errors(importer.issues)) {
                importer.add_note(blueprint, identity_note, blueprint_path);
            }
        }
        if (has_errors(importer.issues)) {
            sort_issues(importer.issues);
            return {std::nullopt, std::move(importer.issues)};
        }
        // New automatic notes are present now; retain each craft independently.
        importer.retain_notes(blueprint, blueprint_path);
        // Validate the normalized target before any rule-dependent arithmetic.
        auto target_issues = schemas.validate(blueprint, "apsis-shipyard-v4");
        if (!target_issues.empty()) return {std::nullopt, std::move(target_issues)};
        for (const auto& [key, value] : load_overrides.items()) blueprint.at("loads")[key] = value;
        Json derived;
        try {
            derived = importer.totals(blueprint);
        } catch (const FormulaFailure&) {
            sort_issues(importer.issues);
            return {std::nullopt, std::move(importer.issues)};
        }
        if (has_errors(importer.issues)) {
            sort_issues(importer.issues);
            return {std::nullopt, std::move(importer.issues)};
        }
        if (!performance_totals) {
            detail::add_issue(importer.issues, {"pending_validation", "warning", "Imported cached results are discarded; structural validation and readiness await issue #50.", "/validation", {{"issue", 50}}});
            detail::add_issue(importer.issues, {"pending_performance", "warning", "Performance is not evaluated by import or structural validation; call perf() for performance results.", "/derived", {{"issue", 51}, {"finding", "F20"}}});
            detail::add_issue(importer.issues, {"pending_docking", "warning", "Docking alignment awaits the F21 convention.", "/derived", {{"issue", 50}, {"findings", {"F21"}}}});
        }
        sort_issues(importer.issues);
        // Migration warnings describe the input history. Keep them in the result
        // while caching only diagnostics reproducible from the normalized export.
        auto validation_issues = importer.issues;
        std::erase_if(validation_issues, [](const Issue& issue) { return issue.code == "migration_note_limit"; });
        Json definition = {{"schema", rules.data().at("schemaIds").at("definition")}, {"blueprint", std::move(blueprint)},
            {"derived", std::move(derived)}, {"validation", {{"ready", nullptr}, {"jumpReady", nullptr}, {"issues", std::move(validation_issues)}}},
            {"rulesVersion", rules.version()}, {"rulesSha256", rules.sha256()}, {"rules", rules.data()}};
        auto output_issues = schemas.validate(definition, "apsis-ship-definition-v4");
        if (!output_issues.empty()) return {std::nullopt, std::move(output_issues)};
        return {ImportedDefinition{std::move(definition), std::move(importer.report)}, std::move(importer.issues)};
    } catch (const detail::IssueLimitReached&) {
        sort_issues(importer.issues);
        return {std::nullopt, std::move(importer.issues)};
    }
}

Result<ImportedDefinition> import_definition(std::string_view bytes, const RulesSnapshot& rules,
                                             const SchemaSet& schemas, InputLimits limits) {
    detail::RoundedFractions rounded_fractions;
    auto parsed = detail::parse_json_with_rounded_fractions(bytes, limits, rounded_fractions);
    if (!parsed.ok()) return {std::nullopt, std::move(parsed.issues)};
    return detail::import_parsed_definition(*parsed.value, rules, schemas, rounded_fractions, {});
}
} // namespace apsis::shipyard
