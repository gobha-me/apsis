#include "dock_test_support.hpp"

#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/validator.hpp>

#include <set>

namespace {
using namespace test;

bool has_issue(const Json &report, std::string_view code) {
  return std::any_of(report.at("issues").begin(), report.at("issues").end(),
                     [&](const Json &item) { return item.at("code") == code; });
}

// C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
// Former pending_at() located a pending_F20 report. Each unavailable output
// now has one nonblocking stat_unavailable warning at its exact output path.
const Json &unavailable_at(const Json &report, std::string_view path) {
  const Json *found = nullptr;
  for (const auto &item : report.at("issues")) {
    if (item.at("code") == "stat_unavailable" && item.at("path") == path) {
      require(found == nullptr,
              "One stat_unavailable per output: " + std::string(path));
      require(
          item.at("severity") == "warning" &&
              !item.at("message").get<std::string>().empty() &&
              item.at("details").at("finding") == "F20" &&
              !item.at("details").at("evaluations").empty(),
          "An unavailable statistic needs a structured, nonblocking "
          "stat_unavailable issue: " +
              std::string(path));
      found = &item;
    }
  }
  if (found)
    return *found;
  throw std::runtime_error("Missing stat_unavailable at " + std::string(path) +
                           ": " + report.at("issues").dump());
}

std::set<std::string> issue_paths(const Json &report, std::string_view code) {
  std::set<std::string> paths;
  for (const auto &item : report.at("issues"))
    if (item.at("code") == code)
      paths.insert(item.at("path").get<std::string>());
  return paths;
}

// C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
// Former import_identities() required the provisional import inventory. Import
// now reports no performance-only diagnostics.
void import_clean(const std::vector<Issue> &issues) {
  for (const auto &item : issues)
    require(item.code != "pending_F20" && item.code != "stat_unavailable" &&
                item.code != "formula_error",
            "Import carries no performance availability: " + item.code);
  require(test::issue(issues, "pending_performance", "/derived"),
          "Import still points callers at perf()");
}

// Every JSON pointer at which the literal string "n/a" appears.
void collect_na(const Json &value, const std::string &path,
                std::set<std::string> &out) {
  if (value.is_string()) {
    if (value == "n/a")
      out.insert(path);
  } else if (value.is_object()) {
    for (const auto &[key, child] : value.items())
      collect_na(child, path + "/" + key, out);
  } else if (value.is_array()) {
    for (std::size_t i = 0; i < value.size(); ++i)
      collect_na(value[i], path + "/" + std::to_string(i), out);
  }
}

std::set<std::string> na_paths(const Json &value,
                               const std::string &prefix = "") {
  std::set<std::string> out;
  collect_na(value, prefix, out);
  return out;
}

std::string dump(const std::set<std::string> &values) {
  return Json(values).dump();
}

Json div_zero(std::string_view formula, std::string path = "") {
  return {{"formula", formula},
          {"formulaPath", "/formulas/" + std::string(formula) + path},
          {"operator", "div"},
          {"denominator", 0}};
}

// Order-independent exact comparison using JSON numeric equality (the
// evaluator reports 0.0 where the expectation spells 0).
void evaluations_are(const Json &report, std::string_view path,
                     const Json &expected) {
  const auto &actual = unavailable_at(report, path).at("details").at(
      "evaluations");
  bool same = actual.size() == expected.size();
  for (const auto &item : expected)
    same = same && std::count(actual.begin(), actual.end(), item) == 1;
  require(same, "Exact unavailable evaluations at " + std::string(path) +
                    ": " + actual.dump());
}

// C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
// Former check_f20() required omitted keys. Now every undefined metric is the
// exact string "n/a" at its path in both performance objects, with exact
// stat_unavailable paths and evaluations, and no other "n/a" anywhere.
void check_unavailable(const Json &report, bool zero_mass, bool ship) {
  require(!report.at("data").is_null(),
          "n/a statistics must retain calculated data, not reject the design");
  require(!has_issue(report, "formula_error") &&
              !has_issue(report, "nonfinite_total") &&
              !has_issue(report, "nonfinite_performance") &&
              !has_issue(report, "pending_F20"),
          "Unavailable statistics are not a formula/nonfinite rejection");
  const auto &data = report.at("data");
  const auto &performance = data.at("performance");
  require(performance == data.at("definition").at("derived").at("performance"),
          "The definition and top-level performance must share n/a values");

  std::set<std::string> outputs{"/sublight/fullBurnSeconds",
                                "/sublight/currentBurnSeconds",
                                "/sublight/exhaustVelocity",
                                "/sublight/deltaV"};
  if (zero_mass) {
    for (const auto *scenario : {"current", "empty", "half", "full"}) {
      require(performance.at("scenarios").at(scenario).at("mass") == 0,
              "A public blank design must actually have zero scenario mass");
      outputs.insert("/scenarios/" + std::string(scenario) + "/acceleration");
      outputs.insert("/scenarios/" + std::string(scenario) + "/range");
    }
    outputs.insert("/fuelToDryMassRatio");
  }
  std::set<std::string> warned;
  for (const auto &output : outputs)
    warned.insert("/performance" + output);
  require(issue_paths(report, "stat_unavailable") == warned,
          "stat_unavailable names exactly the uncomputable outputs: " +
              dump(issue_paths(report, "stat_unavailable")));

  auto expected = outputs;
  if (zero_mass) {
    // Current-scenario copies and dependent ratings follow availability.
    for (const auto *key : {"/acceleration", "/range", "/accelerationRating"})
      expected.insert(key);
    if (ship)
      expected.insert("/underpowered");
  }
  require(na_paths(performance) == expected,
          "\"n/a\" appears exactly at the unavailable metrics: " +
              dump(na_paths(performance)));
  std::set<std::string> derived_expected;
  for (const auto &path : expected)
    derived_expected.insert("/performance" + path);
  require(na_paths(data.at("definition").at("derived")) == derived_expected,
          "The definition carries the same n/a paths");
  require(na_paths(data, "") ==
              [&] {
                std::set<std::string> both;
                for (const auto &path : expected) {
                  both.insert("/performance" + path);
                  both.insert("/definition/derived/performance" + path);
                }
                return both;
              }(),
          "No other data field acquires an n/a stand-in");
  for (const auto *key : {"/fullBurnSeconds", "/currentBurnSeconds",
                          "/exhaustVelocity", "/deltaV"})
    require(performance.at("sublight").at(Json::json_pointer(key)) == "n/a",
            std::string("Exact sublight n/a: ") + key);
  if (!ship)
    require(performance.at("underpowered") == false,
            "A station's ship underpower flag is false, never n/a");
  else if (zero_mass)
    require(performance.at("underpowered") == "n/a",
            "A blank ship without power shortfall has n/a underpower");
  else
    require(performance.at("underpowered").is_boolean(),
            "A positive-mass ship has a determined underpower flag");

  evaluations_are(report, "/performance/sublight/fullBurnSeconds",
                  Json::array({div_zero("burnSeconds")}));
  evaluations_are(report, "/performance/sublight/currentBurnSeconds",
                  Json::array({div_zero("burnSeconds")}));
  evaluations_are(report, "/performance/sublight/exhaustVelocity",
                  Json::array({div_zero("exhaustVelocity")}));
  Json delta = Json::array({{{"formula", "deltaV"},
                             {"formulaPath", "/formulas/deltaV/1"},
                             {"dependency", "exhaustVelocity"}}});
  if (zero_mass)
    delta.push_back(div_zero("deltaV", "/2/1"));
  evaluations_are(report, "/performance/sublight/deltaV", delta);
  if (zero_mass) {
    for (const auto *scenario : {"current", "empty", "half", "full"}) {
      const auto path = "/performance/scenarios/" + std::string(scenario);
      evaluations_are(report, path + "/acceleration",
                      Json::array({div_zero("acceleration")}));
      evaluations_are(report, path + "/range",
                      Json::array({div_zero("range")}));
    }
    evaluations_are(report, "/performance/fuelToDryMassRatio",
                    Json::array({div_zero("fuelToDryMassRatio")}));
  }
}

// A rules snapshot whose named formulas are replaced.
RulesSnapshot with_formulas(const RulesSnapshot &active, const SchemaSet &schema,
                            const Json &formulas) {
  auto changed = active.data();
  for (const auto &[name, formula] : formulas.items())
    changed["formulas"][name] = formula;
  auto loaded = load_rules(canonical_json(changed), schema);
  require(loaded.ok(), "Adjusted formulas must load: " + formulas.dump());
  return std::move(*loaded.value);
}

const Json &formula_error(const Json &report, std::string_view path,
                          std::string_view output) {
  require(report.at("status") == "FAIL" && report.at("pass") == false &&
              report.at("data").is_null(),
          "An independent F10 failure rejects with null data");
  for (const auto &item : report.at("issues"))
    if (item.at("code") == "formula_error" && item.at("path") == path &&
        item.at("severity") == "error" &&
        item.at("details").value("outputPath", std::string()) == output)
      return item;
  throw std::runtime_error("Missing formula_error at " + std::string(path) +
                           " for " + std::string(output) + ": " +
                           report.at("issues").dump());
}
} // namespace

int main() {
  const auto schema = schemas();
  const auto active = rules(schema);
  Suite suite;

  suite.run("performance preserves an upper hold at the compact source limit", [&] {
    auto station = dock_test::base("station");
    station["budget"] = 100000000;
    dock_test::add_module(station, "ladder", 7, 6);
    for (const auto *name : {"Access", "Mezzanine"}) {
      const auto ladder = station.at("nextId").get<int>();
      station["nextId"] = ladder + 1;
      station["decks"].push_back(
          {{"name", name}, {"floors", {{"7,6", true}, {"8,6", true}}},
           {"modules", Json::array({{{"id", ladder}, {"type", "ladder"},
                                     {"x", 7}, {"y", 6}, {"r", 0}}})}});
    }
    station["holds"] = Json::array({{{"x", 8}, {"y", 6}, {"w", 2}, {"h", 2},
                                     {"firstDeck", 1}, {"lastDeck", 2}}});
    auto source = canonical_json(station);
    constexpr std::string_view budget = R"("budget":100000000)";
    const auto budget_pos = source.find(budget);
    require(budget_pos != std::string::npos, "The fixture must have the expected integer budget");
    source.replace(budget_pos, budget.size(), R"("budget":1e8)");
    const auto expanded_source = canonical_json(Json::parse(source));
    require(expanded_source.size() > source.size(),
            "The fixture must expand when serialized after parsing");
    const auto unrestricted = perf(source, active, schema);
    const auto &data = unrestricted.at("data");
    require(unrestricted.at("pass") == true &&
                data.at("structuralPass") == true &&
                data.at("definition").at("blueprint") == station,
            "Performance must retain the full passing blueprint and its upper-deck hold");
    const auto compact_at_cap =
        perf(source, active, schema, {}, InputLimits{.maxBytes = source.size()});
    require(compact_at_cap == unrestricted,
            "Reaching the compact source limit must preserve the full performance result");
    require(
        perf(expanded_source, active, schema, {},
             InputLimits{.maxBytes = expanded_source.size()}) == unrestricted,
        "The expanded spelling must produce the same report at its own cap");
    const auto check_rejection = [&](std::string_view bytes, std::size_t cap) {
      const auto report =
          perf(bytes, active, schema, {}, InputLimits{.maxBytes = cap});
      const auto &issues = report.at("issues");
      require(report.at("status") == "FAIL" && report.at("pass") == false &&
                  report.at("data").is_null() && issues.size() == 1,
              "An over-cap source must fail before structural evaluation");
      const auto &issue = issues.at(0);
      require(issue.at("code") == "resource_limit" &&
                  issue.at("severity") == "error" && issue.at("path") == "",
              "The structured byte-limit error must identify the input root");
    };
    check_rejection(source, source.size() - 1);
    check_rejection(expanded_source, source.size());
  });

  suite.run(
      "public blank sources use active defaults and remain inspectable", [&] {
        for (const auto type : {BlankType::ship, BlankType::station}) {
          const auto blueprint = blank_blueprint(active, type);
          const auto &defaults = active.data().at("defaults");
          const bool station = type == BlankType::station;
          require(blueprint.at("name") ==
                          defaults.at(station ? "stationName" : "shipName") &&
                      blueprint.at("buildType") ==
                          (station ? "station" : "ship") &&
                      blueprint.at("budget") == defaults.at("budget") &&
                      blueprint.at("loads") == defaults.at("loads") &&
                      blueprint.at("decks").size() == active.data()
                                                          .at("limits")
                                                          .at("minDecks")
                                                          .get<std::size_t>(),
                  "Blank authoring defaults must come from active rules");
          const auto source = canonical_json(blueprint);
          const auto imported = import_definition(source, active, schema);
          require(imported.ok(), "A public blank must import normally");
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          import_clean(imported.issues);
          const auto report = perf(source, active, schema);
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          check_unavailable(report, true, !station);
          require(report.at("data").at("structuralPass") == false &&
                      has_issue(report, "required_system"),
                  "Blank structure remains inspectable without inventing "
                  "required systems");
        }
        require(blank_blueprint(active) ==
                    blank_blueprint(active, BlankType::ship),
                "The public blank default must be a ship");
      });

  suite.run(
      "Wayfarer engine-less station preserves valid structure and F20", [&] {
        // Ordinary import accepts the historical source; perf must derive
        // its own values from the blueprint and active rules afterward.
        const auto imported = import_definition(
            read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json"),
            active, schema);
        require(imported.ok(), "Wayfarer must import normally");
        // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
        import_clean(imported.issues);
        const auto report =
            perf(canonical_json(imported.value->definition.at("blueprint")),
                 active, schema);
        // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
        check_unavailable(report, false, false);
        require(report.at("pass") == true && report.at("status") == "PASS" &&
                    report.at("data").at("structuralPass") == true,
                "F20 must not reject or structurally reclassify Wayfarer");
        const auto &performance = report.at("data").at("performance");
        require(performance.at("currentMass").get<double>() > 0 &&
                    performance.at("sublight").at("burnRate") == 0 &&
                    performance.at("acceleration") == 0 &&
                    performance.at("range") == 0,
                "Positive-mass no-thrust/no-drive results remain valid "
                "computed zeros, distinct from excluded formulas");
      });

  suite.run(
      "engine-less positive-mass ship and station omit only undefined metrics",
      [&] {
        for (const auto type : {BlankType::ship, BlankType::station}) {
          auto blueprint = blank_blueprint(active, type);
          blueprint["decks"][0]["floors"]["0,0"] = true;
          const auto source = canonical_json(blueprint);
          const auto imported = import_definition(source, active, schema);
          require(imported.ok(), "The engine-less design must import normally");
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          import_clean(imported.issues);
          const auto report = perf(source, active, schema);
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          check_unavailable(report, false, type == BlankType::ship);
          const auto &performance = report.at("data").at("performance");
          require(performance.at("dryMass").get<double>() > 0 &&
                      performance.at("acceleration") == 0 &&
                      performance.at("range") == 0 &&
                      performance.at("fuelToDryMassRatio") == 0 &&
                      has_issue(report, "required_system"),
                  "Engine-less nonblank designs retain legitimate zeros "
                  "and ordinary structural faults");
          for (const auto *scenario : {"current", "empty", "half", "full"})
            require(performance.at("scenarios").at(scenario).at("acceleration") == 0 &&
                        performance.at("scenarios").at(scenario).at("range") == 0,
                    "Computed zero stays a number in every scenario");
          require(performance.at("accelerationRating").is_string() &&
                      performance.at("accelerationRating") != "n/a",
                  "A computed zero acceleration still has an ordinary rating");
          require(performance.at("underpowered") ==
                      (type == BlankType::ship),
                  "A zero-acceleration ship is determinably underpowered");
        }
      });

  suite.run("computed station metrics carry no stat_unavailable", [&] {
    const auto source =
        read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json");
    auto changed = active.data();
    changed["formulas"]["burnSeconds"] = 1;
    changed["formulas"]["exhaustVelocity"] = 2;
    changed["formulas"]["deltaV"] = 3;
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "Constant sublight formulas must load as rules");

    const auto imported = import_definition(source, *loaded.value, schema);
    require(imported.ok(), "Wayfarer must import under the custom rules");
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    import_clean(imported.issues);
    const auto validated = validate(source, *loaded.value, schema);
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    require(validated.at("pass") == true &&
                !has_issue(validated, "pending_F20") &&
                !has_issue(validated, "stat_unavailable"),
            "Structural validation carries no performance availability");

    const auto report = perf(source, *loaded.value, schema);
    require(report.at("pass") == true, "Wayfarer must remain accepted");
    const auto &sublight = report.at("data").at("performance").at("sublight");
    require(
        sublight.at("burnRate") == 0 && sublight.at("fullBurnSeconds") == 1 &&
            sublight.at("currentBurnSeconds") == 1 &&
            sublight.at("exhaustVelocity") == 2 && sublight.at("deltaV") == 3,
        "Accepted constants produce all four engine-less outputs");
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    require(!has_issue(report, "pending_F20") &&
                !has_issue(report, "stat_unavailable") &&
                na_paths(report.at("data")).empty(),
            "Perf has no unavailable statistic when all outputs evaluate");
  });

  for (const auto *operation : {"add", "mul"}) {
    suite.run(
        "F20 does not hide a nonfinite " + std::string(operation) + " prefix",
        [&] {
          auto changed = active.data();
          changed["formulas"]["acceleration"] =
              Json::array({operation, 1e308, 1e308,
                           Json::array({"div", "thrust", "mass"})});
          const auto loaded = load_rules(canonical_json(changed), schema);
          require(loaded.ok(),
                  "Finite operands must load as an active formula");
          const auto source = canonical_json(blank_blueprint(*loaded.value));
          require(import_definition(source, *loaded.value, schema).ok(),
                  "The blank must import before the acceleration calculation");

          const auto report = perf(source, *loaded.value, schema);
          require(report.at("status") == "FAIL" && report.at("data").is_null(),
                  "A known intermediate overflow must reject even beside F20");
          const auto &issues = report.at("issues");
          require(
              std::any_of(
                  issues.begin(), issues.end(),
                  [](const Json &item) {
                    return item.at("code") == "formula_error" &&
                           item.at("severity") == "error" &&
                           item.at("path") == "/formulas/acceleration" &&
                           item.at("details").at("outputPath") ==
                               "/performance/scenarios/current/acceleration";
                  }),
              "The failed intermediate must identify its formula and output");
        });
  }

  suite.run("blank deltaV: literal ln(0) is F10, ln(startMass) is n/a", [&] {
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    // A literal ln(0) fails for every admissible mass, so it is an
    // independent F10 failure even on a blank.
    const auto literal =
        with_formulas(active, schema, {{"deltaV", Json::array({"ln", 0})}});
    // ln(startMass) is defined for any positive start mass, so a zero start
    // mass makes it unavailable rather than invalid.
    const auto dependent = with_formulas(
        active, schema, {{"deltaV", Json::array({"ln", "startMass"})}});
    for (const auto type : {BlankType::ship, BlankType::station}) {
      // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
      const auto rejected = perf(
          canonical_json(blank_blueprint(literal, type)), literal, schema);
      const auto &failure = formula_error(rejected, "/formulas/deltaV",
                                          "/performance/sublight/deltaV");
      require(failure.at("details").at("operator") == "ln" &&
                  failure.at("details").at("operand") == 0,
              "The literal ln(0) rejection names the zero operand");
      require(!has_issue(rejected, "stat_unavailable") ||
                  issue_paths(rejected, "stat_unavailable")
                          .count("/performance/sublight/deltaV") == 0,
              "The literal ln(0) is never reported as unavailable");

      const auto report = perf(canonical_json(blank_blueprint(dependent, type)),
                               dependent, schema);
      require(!report.at("data").is_null() &&
                  !has_issue(report, "formula_error"),
              "ln(startMass) at zero start mass must not reject calculation");
      require(report.at("data").at("performance").at("sublight").at("deltaV") ==
                  "n/a",
              "ln(startMass) at zero start mass is n/a");
      evaluations_are(report, "/performance/sublight/deltaV",
                      Json::array({{{"formula", "deltaV"},
                                    {"formulaPath", "/formulas/deltaV"},
                                    {"operator", "ln"},
                                    {"operand", 0}}}));
    }
  });

  for (const auto *type : {"ship", "station"}) {
    suite.run(std::string("separately authored zero-cell ") + type +
                  " JSON follows active deck bounds",
              [&] {
                const auto &limits = active.data().at("limits");
                const auto min_decks = limits.at("minDecks").get<std::size_t>();
                const auto max_decks = limits.at("maxDecks").get<std::size_t>();
                const auto authored = [&](std::size_t decks) {
                  auto source = blank(type);
                  source["decks"] = Json::array();
                  for (std::size_t d = 0; d < decks; ++d)
                    source["decks"].push_back(
                        {{"name", "Empty " + std::to_string(d)},
                         {"floors", Json::object()},
                         {"modules", Json::array()}});
                  return source;
                };
                for (const auto decks : {min_decks, max_decks}) {
                  const auto source = authored(decks);
                  const auto imported =
                      import_definition(canonical_json(source), active, schema);
                  require(imported.ok(),
                          "A zero-cell JSON blueprint within deck bounds imports");
                  import_clean(imported.issues);
                  require(imported.value->definition.at("blueprint") == source,
                          "Zero-cell JSON is preserved without added cells");
                  const auto report = perf(canonical_json(source), active, schema);
                  // check_unavailable requires non-null data: n/a, not rejection.
                  check_unavailable(report, true,
                                    std::string_view(type) == "ship");
                  require(report.at("data").at("definition").at("blueprint") ==
                              source,
                          "perf retains the authored blank exactly");
                }
                for (const auto decks : {min_decks - 1, max_decks + 1}) {
                  const auto bytes = canonical_json(authored(decks));
                  require(!import_definition(bytes, active, schema).ok(),
                          "Deck count outside active bounds is rejected: " +
                              std::to_string(decks));
                  const auto report = perf(bytes, active, schema);
                  require(report.at("pass") == false &&
                              report.at("data").is_null() &&
                              !has_issue(report, "stat_unavailable"),
                          "Out-of-bounds zero-cell JSON is not reported as n/a");
                }
              });
  }

  suite.run("nested divisor depending on zero mass is n/a; constant zero is F10",
            [&] {
              // thrust / (2 * mass) is defined for every positive mass.
              const auto nested = with_formulas(
                  active, schema,
                  {{"acceleration",
                    Json::array({"add", 1,
                                 Json::array({"div", "thrust",
                                              Json::array({"mul", 2, "mass"})})})}});
              const auto report =
                  perf(canonical_json(blank_blueprint(nested)), nested, schema);
              require(!report.at("data").is_null() &&
                          !has_issue(report, "formula_error"),
                      "A nested mass-dependent divisor is unavailable, not invalid");
              for (const auto *scenario : {"current", "empty", "half", "full"}) {
                const auto path = "/performance/scenarios/" +
                                  std::string(scenario) + "/acceleration";
                require(report.at("data").at(Json::json_pointer(path)) == "n/a",
                        "Nested blank acceleration is n/a: " + path);
                evaluations_are(report, path,
                                Json::array({div_zero("acceleration", "/2")}));
              }
              // Positive mass: the same nested formula is an ordinary number.
              auto floored = blank_blueprint(nested);
              floored["decks"][0]["floors"]["0,0"] = true;
              const auto computed =
                  perf(canonical_json(floored), nested, schema);
              require(computed.at("data")
                              .at("performance")
                              .at("acceleration") == 1 &&
                          issue_paths(computed, "stat_unavailable").count(
                              "/performance/scenarios/current/acceleration") == 0,
                      "1 + 0/(2*mass) is exactly 1 at positive mass");

              // An enclosing logarithm that is non-positive for every
              // admissible mass is an independent F10 failure.
              const auto impossible = with_formulas(
                  active, schema,
                  {{"acceleration",
                    Json::array({"ln", Json::array({"mul", -1,
                                                    Json::array({"div", "thrust",
                                                                 "mass"})})})}});
              const auto rejected = perf(canonical_json(blank_blueprint(impossible)),
                                         impossible, schema);
              formula_error(rejected, "/formulas/acceleration",
                            "/performance/scenarios/current/acceleration");
              // An enclosing divisor that is literally zero is also F10.
              const auto zero = with_formulas(
                  active, schema,
                  {{"acceleration",
                    Json::array({"div", Json::array({"div", "thrust", "mass"}),
                                 0})}});
              formula_error(perf(canonical_json(blank_blueprint(zero)), zero,
                                 schema),
                            "/formulas/acceleration",
                            "/performance/scenarios/current/acceleration");
            });

  suite.run("engine-dependent divisor with a narrow valid burn-rate region", [&] {
    // The availability bound is the largest admissible summed burn rate:
    // every grid cell on every deck holding the highest-rate part.
    const auto &data = active.data();
    double largest = 0;
    for (const auto &part : data.at("parts"))
      largest = std::max(largest, part.value("burnRate", 0.0));
    const double modules =
        std::min(data.at("limits").at("maxModuleId").get<double>(),
                 data.at("grid").at("w").get<double>() *
                     data.at("grid").at("h").get<double>() *
                     data.at("limits").at("maxDecks").get<double>());
    const double bound = modules * largest;
    require(bound > 0, "Active rules must have a positive burn-rate part");
    const auto source =
        read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json");
    const auto burn = [&](double offset) {
      return with_formulas(
          active, schema,
          {{"burnSeconds",
            Json::array({"ln", Json::array({"sub", "burnRate", offset})})}});
    };
    // Only burn rates in (offset, bound] are valid: a narrow region.
    const auto narrow = burn(bound * (1 - 1e-6));
    const auto report = perf(source, narrow, schema);
    require(report.at("pass") == true && !has_issue(report, "formula_error"),
            "A reachable valid burn-rate region makes the engine-less value n/a");
    for (const auto *output : {"fullBurnSeconds", "currentBurnSeconds"}) {
      const auto path = "/performance/sublight/" + std::string(output);
      require(report.at("data").at(Json::json_pointer(path)) == "n/a",
              "Narrow region burn time is n/a: " + path);
      const auto &evaluations =
          unavailable_at(report, path).at("details").at("evaluations");
      require(evaluations.size() == 1 &&
                  evaluations[0].at("formulaPath") == "/formulas/burnSeconds" &&
                  evaluations[0].at("operator") == "ln" &&
                  evaluations[0].at("operand").get<double>() < 0,
              "The unavailable evaluation names the logarithm");
    }
    // Beyond every admissible burn rate the logarithm can never be valid.
    const auto beyond = burn(bound * (1 + 1e-6));
    formula_error(perf(source, beyond, schema), "/formulas/burnSeconds",
                  "/performance/sublight/fullBurnSeconds");
    // An engine-equipped design evaluates the same formula concretely.
    const auto wren = read("fixtures/v3/apsis-wren-definition-v3.json");
    const auto concrete = perf(wren, narrow, schema);
    require(concrete.at("data").is_null() &&
                !has_issue(concrete, "stat_unavailable"),
            "Engines make the burn rate known, so ln of a negative is F10");
  });

  suite.run("valid loaded scenarios have no n/a or stat_unavailable", [&] {
    const auto source = read("fixtures/v3/apsis-wren-definition-v3.json");
    for (const auto &loads :
         {LoadFractions{}, LoadFractions{.cargo = 1, .jumpFuel = 1,
                                         .sublightFuel = 1}}) {
      const auto report = perf(source, active, schema, loads);
      require(report.at("pass") == true && !report.at("data").is_null(),
              "Wren performance passes");
      require(!has_issue(report, "stat_unavailable") &&
                  !has_issue(report, "pending_F20") &&
                  na_paths(report.at("data")).empty(),
              "A fully computable design reports only numbers: " +
                  dump(na_paths(report.at("data"))));
      const auto &performance = report.at("data").at("performance");
      for (const auto *scenario : {"current", "empty", "half", "full"}) {
        const auto &values = performance.at("scenarios").at(scenario);
        require(values.at("acceleration").get<double>() > 0 &&
                    values.at("range").get<double>() > 0,
                "Every loaded scenario has positive numeric statistics");
      }
      for (const auto *key : {"fullBurnSeconds", "currentBurnSeconds",
                              "exhaustVelocity", "deltaV"})
        require(performance.at("sublight").at(key).is_number(),
                std::string("Engine-equipped sublight value is numeric: ") +
                    key);
      require(performance.at("underpowered").is_boolean() &&
                  performance.at("accelerationRating") != "n/a",
              "Dependent fields stay determined");
    }
  });

  suite.run("a blank with positive current mass rejects undefined deltaV", [&] {
    constexpr double current_mass = 3.25;
    auto changed = active.data();
    changed["formulas"]["loadedMass"] = current_mass;
    // Make the zero dry-mass space calculations defined so perf reaches deltaV.
    changed["formulas"]["acceleration"] = "thrust";
    changed["formulas"]["range"] = "rating";
    changed["formulas"]["deltaV"] = Json::array({"ln", 0});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "The adjusted mass and deltaV formulas must load");
    for (const auto *type : {"ship", "station"}) {
      const auto source = canonical_json(blank(type));
      const auto imported = import_definition(source, *loaded.value, schema);
      require(imported.ok(), "Direct totals succeed for the empty blueprint");
      const auto &totals = imported.value->definition.at("derived");
      require(totals.at("dryMass") == 0 &&
                  totals.at("currentMass") == current_mass,
              "The case must have positive current mass and zero dry mass");

      const auto report = perf(source, *loaded.value, schema);
      require(report.at("status") == "FAIL" && report.at("pass") == false &&
                  report.at("data").is_null(),
              "F10 rejects ln(0) at positive current mass");
      const auto &issues = report.at("issues");
      const auto failure =
          std::find_if(issues.begin(), issues.end(), [](const Json &item) {
            return item.at("code") == "formula_error" &&
                   item.at("path") == "/formulas/deltaV";
          });
      require(failure != issues.end(), "The error identifies the deltaV rule");
      const auto &details = failure->at("details");
      require(failure->at("severity") == "error" &&
                  details.at("operator") == "ln" &&
                  details.at("operand") == 0 &&
                  details.at("outputPath") == "/performance/sublight/deltaV",
              "The error identifies the failed deltaV calculation");
    }
  });

  return suite.finish();
}
