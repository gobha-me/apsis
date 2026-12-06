#include "test_support.hpp"

#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/validator.hpp>

#include <set>

namespace {
using namespace test;

bool has_issue(const Json &report, std::string_view code) {
  return std::any_of(report.at("issues").begin(), report.at("issues").end(),
                     [&](const Json &item) { return item.at("code") == code; });
}

const Json &formula_error_at(const Json &report, std::string_view path,
                            std::string_view output) {
  require(report.at("status") == "FAIL" && report.at("pass") == false &&
              report.at("data").is_null(),
          "Invalid arithmetic must reject calculation with null data");
  for (const auto &entry : report.at("issues")) {
    if (entry.at("code") == "formula_error" && entry.at("path") == path &&
        entry.at("severity") == "error" &&
        entry.at("details").at("outputPath") == output)
      return entry;
  }
  throw std::runtime_error("Missing formula_error at " + std::string(path) +
                           ": " + report.at("issues").dump());
}

const Json &unavailable_at(const Json &report, std::string_view path) {
  for (const auto &item : report.at("issues")) {
    if (item.at("code") == "stat_unavailable" && item.at("path") == path) {
      require(
          item.at("severity") == "warning" &&
              !item.at("message").get<std::string>().empty() &&
              item.at("details").at("finding") == "F20" &&
              !item.at("details").at("evaluations").empty(),
          "An unavailable stat needs a structured, nonblocking resolved issue: " +
              std::string(path));
      require(std::count_if(report.at("issues").begin(), report.at("issues").end(),
                            [&](const Json &entry) {
        return entry.at("code") == "stat_unavailable" && entry.at("path") == path;
      }) == 1, "Each unavailable output has exactly one diagnostic");
      std::set<std::string> evaluations;
      for (const auto &entry : item.at("details").at("evaluations"))
        require(evaluations.insert(entry.dump()).second,
                "Ordinary unavailable output evaluation identities are unique");
      return item;
    }
  }
  throw std::runtime_error("Missing stat_unavailable at " + std::string(path) +
                           ": " + report.at("issues").dump());
}

void unavailable_values(const Json &value, bool zero_mass) {
  std::set<std::string> excluded{"burnSeconds", "fullBurnSeconds",
                                 "currentBurnSeconds", "exhaustVelocity",
                                 "deltaV"};
  if (zero_mass) {
    excluded.insert("acceleration");
    excluded.insert("range");
    excluded.insert("fuelToDryMassRatio");
  }
  if (value.is_object()) {
    for (const auto &[key, child] : value.items()) {
      if (excluded.contains(key))
        require(child == "n/a", "Undefined metrics use exact n/a: " + key);
      unavailable_values(child, zero_mass);
    }
  } else if (value.is_array()) {
    for (const auto &child : value)
      unavailable_values(child, zero_mass);
  }
}

void output_unavailable(const Json &report, const std::string &path,
                    std::string_view formula) {
  const auto &issue = unavailable_at(report, path);
  const Json::json_pointer metric_path(
      path.substr(std::string("/performance").size()));
  require(report.at("data").at("performance").at(metric_path) == "n/a",
          "The unavailable output path must contain exact n/a: " + path);
  for (const auto &evaluation : issue.at("details").at("evaluations")) {
    require(evaluation.at("formula") == formula &&
                evaluation.at("formulaPath")
                    .get<std::string>()
                    .starts_with("/formulas/" + std::string(formula)),
            "An unavailable formula must identify its active rules path: " + path);
  }
}

void check_f20(const Json &report, bool zero_mass) {
  require(!report.at("data").is_null(),
          "F20 exclusions must retain calculated data, not reject the design");
  require(!has_issue(report, "formula_error") &&
              !has_issue(report, "nonfinite_total") &&
              !has_issue(report, "nonfinite_performance"),
          "Unavailable stats must remain nonblocking");
  require(!has_issue(report, "pending_F20"),
          "Resolved stats must not retain speculative importer pending metadata");
  const auto &data = report.at("data");
  const auto &performance = data.at("performance");
  require(performance == data.at("definition").at("derived").at("performance"),
          "The definition and top-level performance must share unavailable values");
  unavailable_values(performance, zero_mass);
  unavailable_values(data.at("definition").at("derived"), zero_mass);
  output_unavailable(report, "/performance/sublight/fullBurnSeconds",
                 "burnSeconds");
  output_unavailable(report, "/performance/sublight/currentBurnSeconds",
                 "burnSeconds");
  output_unavailable(report, "/performance/sublight/exhaustVelocity",
                 "exhaustVelocity");
  output_unavailable(report, "/performance/sublight/deltaV", "deltaV");
  const auto &delta = unavailable_at(report, "/performance/sublight/deltaV");
  require(
      std::any_of(delta.at("details").at("evaluations").begin(),
                  delta.at("details").at("evaluations").end(),
                  [](const Json &evaluation) {
                    return evaluation.value("dependency", std::string()) ==
                           "exhaustVelocity";
                  }),
      "Unavailable deltaV must identify its unavailable exhaustVelocity dependency");
  if (zero_mass) {
    for (const auto *key : {"acceleration", "range", "fuelToDryMassRatio",
                            "accelerationRating"})
      require(performance.at(key) == "n/a",
              "Every unavailable summary uses exact n/a: " + std::string(key));
    for (const auto *scenario : {"current", "empty", "half", "full"}) {
      const auto path = "/performance/scenarios/" + std::string(scenario);
      require(performance.at("scenarios").at(scenario).at("mass") == 0,
              "A zero-mass design has zero mass in every scenario");
      output_unavailable(report, path + "/acceleration", "acceleration");
      output_unavailable(report, path + "/range", "range");
    }
    output_unavailable(report, "/performance/fuelToDryMassRatio",
                   "fuelToDryMassRatio");
  }
}
} // namespace

int main() {
  const auto schema = schemas();
  const auto active = rules(schema);
  Suite suite;

  suite.run("holds stay pending at the exact source byte cap", [&] {
    // Parsing expands both exponent spellings when the tree is serialized.
    constexpr std::string_view source =
        R"({"schema":"apsis-shipyard-v3","name":"Hold","budget":1e8,)"
        R"("decks":[{"name":"D","floors":{},"modules":[]}],)"
        R"("nextId":1e9,"holds":[]})";
    const auto unrestricted = perf(source, active, schema);
    const auto &issues = unrestricted.at("issues");
    require(unrestricted.at("pass") == false &&
                unrestricted.at("data").is_null() && issues.size() == 7,
            "A valid hold request returns exactly the seven pending findings");
    for (const auto number : {11, 12, 13, 14, 15, 16, 17}) {
      const auto finding = "F" + std::to_string(number);
      require(std::any_of(issues.begin(), issues.end(),
                          [&](const Json &item) {
                            return item.at("code") == "pending_" + finding &&
                                   item.at("path") == "/holds" &&
                                   item.at("severity") == "error";
                          }),
              "The hold request must report " + finding);
    }
    require(
        perf(source, active, schema, {},
             InputLimits{.maxBytes = source.size()}) == unrestricted,
        "An exact byte cap must apply to the source and retain pending holds");
    require(has_issue(perf(source, active, schema, {},
                           InputLimits{.maxBytes = source.size() - 1}),
                      "resource_limit"),
            "A source one byte above the cap must still be rejected");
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
          const auto report = perf(source, active, schema);
          check_f20(report, true);
          const auto &underpowered =
              report.at("data").at("performance").at("underpowered");
          require(station ? underpowered == false : underpowered == "n/a",
                  "A blank station is never underpowered and a blank ship "
                  "needs acceleration to decide");
          require(report.at("data").at("structuralPass") == false &&
                      has_issue(report, "required_system"),
                  "Blank structure remains inspectable without inventing "
                  "required systems");
        }
        require(blank_blueprint(active) ==
                    blank_blueprint(active, BlankType::ship),
                "The public blank default must be a ship");
      });

  suite.run("Wayfarer checks the divisor when exhaust velocity is unavailable", [&] {
    const auto imported = import_definition(
        read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json"),
        active, schema);
    require(imported.ok(), "Wayfarer must import normally");
    auto changed = active.data();
    changed["formulas"]["deltaV"] = Json::array({"div", "exhaustVelocity", 0});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "A well-shaped deltaV division must load as rules");
    const auto report =
        perf(canonical_json(imported.value->definition.at("blueprint")),
             *loaded.value, schema);
    require(report.at("status") == "FAIL" && report.at("pass") == false &&
                report.at("data").is_null(),
            "The known zero divisor rejects Wayfarer calculation");
    const auto &issues = report.at("issues");
    require(std::any_of(issues.begin(), issues.end(), [](const Json &entry) {
              if (entry.at("code") != "formula_error" ||
                  entry.at("path") != "/formulas/deltaV")
                return false;
              const auto &details = entry.at("details");
              return entry.at("severity") == "error" &&
                     !entry.at("message").get<std::string>().empty() &&
                     details.at("operator") == "div" &&
                     details.at("denominator") == 0 &&
                     details.at("outputPath") == "/performance/sublight/deltaV";
            }),
            "F10 reports the deltaV division by zero at its formula and output");

    changed["formulas"]["deltaV"] = Json::array({"div", 0, "exhaustVelocity"});
    const auto reversed = load_rules(canonical_json(changed), schema);
    require(reversed.ok(), "A well-shaped deltaV division must load as rules");
    check_f20(perf(canonical_json(imported.value->definition.at("blueprint")),
                   *reversed.value, schema), false);
  });

  // With these rules a fitted compact engine (0.001 t/s) gives exhaust
  // velocity 1000, the largest attainable value. Check the same expression
  // on a real powered craft and on designs with no fitted engine.
  struct ExhaustCase {
    const char *name;
    Json divisor;
    double skiff_delta;
  };
  for (const auto &test : {
           ExhaustCase{"positive reciprocal", "exhaustVelocity", 0.001},
           ExhaustCase{"just inside the stock upper bound",
                       Json::array({"max", 0, Json::array({"sub", "exhaustVelocity", 999})}),
                       1},
           ExhaustCase{"at the stock upper bound",
                       Json::array({"max", 0, Json::array({"sub", "exhaustVelocity", 1000})}),
                       0},
           ExhaustCase{"identically zero dependent divisor",
                       Json::array({"mul", "exhaustVelocity", 0}), 0},
       }) {
    suite.run(std::string("deltaV exhaust dependency: ") + test.name, [&] {
      auto changed = active.data();
      changed["formulas"]["exhaustVelocity"] = Json::array({"div", 1, "burnRate"});
      changed["formulas"]["deltaV"] = Json::array({"div", 1, test.divisor});
      const auto loaded = load_rules(canonical_json(changed), schema);
      require(loaded.ok(), "The dependency expressions must load as real rules");
      constexpr auto output = "/performance/sublight/deltaV";

      const auto skiff = perf(read("fixtures/v3/apsis-skiff-definition-v3.json"),
                              *loaded.value, schema);
      if (test.skiff_delta > 0) {
        require(skiff.at("pass") == true, "Skiff must compute the valid expression");
        const auto &sublight = skiff.at("data").at("performance").at("sublight");
        require(numerically_equal(sublight.at("burnRate").get<double>(), 0.001,
                                  *loaded.value) &&
                    numerically_equal(sublight.at("exhaustVelocity").get<double>(), 1000,
                                      *loaded.value) &&
                    numerically_equal(sublight.at("deltaV").get<double>(), test.skiff_delta,
                                      *loaded.value) &&
                    !has_issue(skiff, "stat_unavailable"),
                "The powered control must return the actual numeric results");
      } else {
        const auto &error = formula_error_at(skiff, "/formulas/deltaV", output);
        require(error.at("details").at("denominator") == 0,
                "The powered control must expose the zero divisor");
      }

      for (const auto &source : {
               canonical_json(blank_blueprint(*loaded.value)),
               read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json")}) {
        const auto report = perf(source, *loaded.value, schema);
        if (test.skiff_delta > 0) {
          require(!has_issue(report, "formula_error"),
                  "The missing engine must not reject a formula computable on Skiff");
          output_unavailable(report, "/performance/sublight/exhaustVelocity", "exhaustVelocity");
          output_unavailable(report, output, "deltaV");
          const auto &evaluations =
              unavailable_at(report, output).at("details").at("evaluations");
          require(evaluations.size() == 1 &&
                      evaluations[0].at("dependency") == "exhaustVelocity",
                  "The unavailable dependent stat must identify the missing exhaust velocity");
        } else {
          formula_error_at(report, "/formulas/deltaV", output);
          require(std::none_of(report.at("issues").begin(), report.at("issues").end(),
                              [&](const Json &entry) {
                                return entry.at("code") == "stat_unavailable" &&
                                       entry.at("path") == output;
                              }),
                  "A universally zero divisor must remain F10, even without an engine");
        }
      }
    });
  }

  for (const auto *op : {"add", "mul"}) {
    suite.run(std::string("Wayfarer rejects overflow in deltaV ") + op +
                  " before unavailable exhaust velocity", [&] {
      const auto imported = import_definition(
          read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json"),
          active, schema);
      require(imported.ok(), "Wayfarer must import normally");
      auto changed = active.data();
      changed["formulas"]["deltaV"] =
          Json::array({op, 1e308, 1e308, "exhaustVelocity"});
      const auto loaded = load_rules(canonical_json(changed), schema);
      require(loaded.ok(), "Finite operands must load as real rules");
      const auto report =
          perf(canonical_json(imported.value->definition.at("blueprint")),
               *loaded.value, schema);
      const auto &error = formula_error_at(
          report, "/formulas/deltaV", "/performance/sublight/deltaV");
      require(error.at("message") == "Formula intermediate result is not finite.",
              "F10 identifies the independently overflowing prefix");
    });

    suite.run(std::string("blank acceleration rejects overflow in ") + op +
                  " before a zero-mass division", [&] {
      auto changed = active.data();
      changed["formulas"]["acceleration"] =
          Json::array({op, 1e308, 1e308, Json::array({"div", "thrust", "mass"})});
      const auto loaded = load_rules(canonical_json(changed), schema);
      require(loaded.ok(), "Finite operands must load as real rules");
      const auto report = perf(canonical_json(blank_blueprint(*loaded.value)),
                               *loaded.value, schema);
      formula_error_at(report, "/formulas/acceleration",
                       "/performance/scenarios/current/acceleration");
    });
  }

  suite.run("F10 rejects unavoidable overflow after a zero-mass operand", [&] {
    auto changed = active.data();
    const auto factor =
        Json::array({"max", 1, Json::array({"div", 1, "mass"})});
    auto &acceleration = changed["formulas"]["acceleration"];
    acceleration = Json::array({"mul", factor, 4, 2});
    const auto finite = load_rules(canonical_json(changed), schema);
    require(finite.ok(), "The finite multiplication must load as rules");

    const auto blank = canonical_json(blank_blueprint(*finite.value));
    const auto wren = read("fixtures/v3/apsis-wren-definition-v3.json");
    const auto computed = perf(wren, *finite.value, schema);
    require(computed.at("pass") == true &&
                computed.at("data").at("performance").at("acceleration") == 8,
            "Wren's positive mass leaves a finite product");
    constexpr auto output = "/performance/scenarios/current/acceleration";
    output_unavailable(perf(blank, *finite.value, schema), output,
                       "acceleration");

    // Once the inner division computes, max guarantees a factor of at least
    // one. The product still exceeds the finite double range.
    acceleration[2] = 1e308;
    const auto overflowing = load_rules(canonical_json(changed), schema);
    require(overflowing.ok(), "Finite factors must load as rules");
    for (const auto &source : {wren, blank}) {
      const auto rejected = perf(source, *overflowing.value, schema);
      formula_error_at(rejected, "/formulas/acceleration", output);
    }
  });

  suite.run(
      "Wayfarer engine-less station preserves valid structure and F20", [&] {
        // Ordinary import accepts the historical source; perf must derive
        // its own values from the blueprint and active rules afterward.
        const auto imported = import_definition(
            read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json"),
            active, schema);
        require(imported.ok(), "Wayfarer must import normally");
        const auto report =
            perf(canonical_json(imported.value->definition.at("blueprint")),
                 active, schema);
        check_f20(report, false);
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
      "engine-less positive-mass ship and station mark only undefined metrics n/a",
      [&] {
        for (const auto type : {BlankType::ship, BlankType::station}) {
          auto blueprint = blank_blueprint(active, type);
          blueprint["decks"][0]["floors"]["0,0"] = true;
          const auto source = canonical_json(blueprint);
          const auto imported = import_definition(source, active, schema);
          require(imported.ok(), "The engine-less design must import normally");
          const auto report = perf(source, active, schema);
          check_f20(report, false);
          const auto &performance = report.at("data").at("performance");
          require(performance.at("dryMass").get<double>() > 0 &&
                      performance.at("acceleration") == 0 &&
                      performance.at("range") == 0 &&
                      performance.at("fuelToDryMassRatio") == 0 &&
                      has_issue(report, "required_system"),
                  "Engine-less nonblank designs retain legitimate zeros "
                  "and ordinary structural faults");
          require(performance.at("underpowered") == (type == BlankType::ship),
                  "Known weak acceleration makes only the ship underpowered");
        }
      });

  suite.run("computed station metrics have no F20 diagnostics", [&] {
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
    const Json import_report = {{"issues", imported.issues}};
    const auto validation = validate(source, *loaded.value, schema);
    for (const auto *phase : {&import_report, &validation}) {
      require(!has_issue(*phase, "pending_F20") &&
                  !has_issue(*phase, "stat_unavailable"),
              "Import and structural validation leave F20 to performance");
    }

    const auto report = perf(source, *loaded.value, schema);
    require(report.at("pass") == true, "Wayfarer must remain accepted");
    const auto &sublight = report.at("data").at("performance").at("sublight");
    require(
        sublight.at("burnRate") == 0 && sublight.at("fullBurnSeconds") == 1 &&
            sublight.at("currentBurnSeconds") == 1 &&
            sublight.at("exhaustVelocity") == 2 && sublight.at("deltaV") == 3,
        "Accepted constants produce all four engine-less outputs");
    require(!has_issue(report, "pending_F20") &&
                !has_issue(report, "stat_unavailable"),
            "Perf has no F20 issue when all the outputs were evaluated");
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

  suite.run("data-zero deltaV logarithm uses n/a", [&] {
    auto changed = active.data();
    // Exercise the logarithm independently of the usual endMass division,
    // whose failure prevents the enclosing logarithm from being evaluated.
    changed["formulas"]["deltaV"] = Json::array({"ln", "startMass"});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "A well-formed ln expression must load as rules");
    for (const auto type : {BlankType::ship, BlankType::station}) {
      const auto report =
          perf(canonical_json(blank_blueprint(*loaded.value, type)),
               *loaded.value, schema);
      require(!report.at("data").is_null() &&
                  !has_issue(report, "formula_error"),
              "The exact blank ln(0) exclusion must not reject calculation");
      output_unavailable(report, "/performance/sublight/deltaV", "deltaV");
      const auto &evaluations =
          unavailable_at(report, "/performance/sublight/deltaV")
              .at("details")
              .at("evaluations");
      require(evaluations.size() == 1 &&
                  evaluations[0].at("operator") == "ln" &&
                  evaluations[0].at("operand") == 0,
              "The unavailable stat must identify the data-zero logarithm");
      unavailable_values(report.at("data").at("performance"), true);
      unavailable_values(report.at("data").at("definition").at("derived"), true);
    }
  });

  suite.run("wrapped zero design mass leaves acceleration unavailable", [&] {
    auto changed = active.data();
    changed["formulas"]["acceleration"] =
        Json::array({"div", "thrust", Json::array({"add", "mass", 0})});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "A wrapped-mass division must load as real rules");
    const auto report = perf(canonical_json(blank_blueprint(*loaded.value)),
                             *loaded.value, schema);
    check_f20(report, true);
  });

  suite.run("a stock engine makes the narrow burn-rate window computable", [&] {
    auto changed = active.data();
    const auto divisor = Json::array(
        {"max", 0, Json::array(
                       {"min", "burnRate", Json::array({"sub", 0.01, "burnRate"})})});
    changed["formulas"]["burnSeconds"] = Json::array({"div", "fuel", divisor});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "The burn-rate expression must load as real rules");

    const auto control = perf(read("fixtures/v3/apsis-skiff-definition-v3.json"),
                              *loaded.value, schema);
    const auto &sublight = control.at("data").at("performance").at("sublight");
    require(numerically_equal(sublight.at("burnRate").get<double>(), 0.001,
                              *loaded.value) &&
                numerically_equal(sublight.at("fullBurnSeconds").get<double>(),
                                  500, *loaded.value),
            "Skiff's compact engine and 0.5 t of fuel give a 500 s burn");

    for (const auto &source :
         {canonical_json(blank_blueprint(*loaded.value)),
          read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json")}) {
      const auto report = perf(source, *loaded.value, schema);
      output_unavailable(report, "/performance/sublight/fullBurnSeconds",
                         "burnSeconds");
      output_unavailable(report, "/performance/sublight/currentBurnSeconds",
                         "burnSeconds");
      require(!has_issue(report, "formula_error"),
              "A design without engines has unavailable burn times");
    }
  });

  // The stock compact engine contributes the least positive burn rate,
  // 0.001 t/s. An interval strictly between zero and that contribution
  // contains no attainable nonzero burn rate, even with mixed engines.
  for (const double upper : {0.0005, 0.001, 0.0015}) {
    suite.run("burn-rate window with upper bound " + std::to_string(upper), [&] {
      auto changed = active.data();
      const auto divisor = Json::array(
          {"max", 0, Json::array({"min", "burnRate",
                                 Json::array({"sub", upper, "burnRate"})})});
      changed["formulas"]["burnSeconds"] = Json::array({"div", 1, divisor});
      const auto loaded = load_rules(canonical_json(changed), schema);
      require(loaded.ok(), "The narrow burn-rate window must load as real rules");
      constexpr auto output = "/performance/sublight/fullBurnSeconds";
      constexpr double compact_rate = 0.001;
      const bool attainable = upper > compact_rate;

      const auto control = perf(read("fixtures/v3/apsis-skiff-definition-v3.json"),
                                *loaded.value, schema);
      if (attainable) {
        require(control.at("pass") == true && !has_issue(control, "stat_unavailable"),
                "The stock compact engine must compute a burn time inside the window");
        const auto &sublight = control.at("data").at("performance").at("sublight");
        require(sublight.at("burnRate") == compact_rate &&
                    numerically_equal(sublight.at("fullBurnSeconds").get<double>(),
                                      1 / (upper - compact_rate), *loaded.value) &&
                    sublight.at("currentBurnSeconds") == sublight.at("fullBurnSeconds"),
                "Both powered burn times must equal the reciprocal of the positive divisor");
      } else {
        const auto &error = formula_error_at(control, "/formulas/burnSeconds", output);
        require(error.at("details").at("denominator") == 0,
                "The smallest stock engine cannot resolve this window");
      }

      for (const auto &source : {
               canonical_json(blank_blueprint(*loaded.value)),
               read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json")}) {
        const auto report = perf(source, *loaded.value, schema);
        if (attainable) {
          require(!has_issue(report, "formula_error"),
                  "A real engine witness makes missing-engine burn times unavailable");
          output_unavailable(report, output, "burnSeconds");
          output_unavailable(report, "/performance/sublight/currentBurnSeconds", "burnSeconds");
        } else {
          const auto &error = formula_error_at(report, "/formulas/burnSeconds", output);
          require(error.at("details").at("operator") == "div" &&
                      error.at("details").at("denominator") == 0,
                  "A window with no attainable positive burn rate remains F10");
          require(std::none_of(report.at("issues").begin(), report.at("issues").end(),
                              [&](const Json &entry) {
                                return entry.at("code") == "stat_unavailable" &&
                                       entry.at("path") == output;
                              }),
                  "A continuous but unattainable burn rate must not justify n/a");
        }
      }
    });
  }

  suite.run("a burn-rate divisor beyond the stock input bounds remains F10", [&] {
    auto changed = active.data();
    // Even one stock engine per grid cell across all five decks gives at most
    // 26 * 24 * 5 * 0.004 = 12.48 t/s, below the threshold of 99 t/s.
    const auto divisor =
        Json::array({"max", 0, Json::array({"sub", "burnRate", 99})});
    changed["formulas"]["burnSeconds"] = Json::array({"div", "fuel", divisor});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "The burn-rate expression must reach evaluation");
    const auto report = perf(canonical_json(blank_blueprint(*loaded.value)),
                             *loaded.value, schema);
    const auto &error = formula_error_at(
        report, "/formulas/burnSeconds", "/performance/sublight/fullBurnSeconds");
    require(error.at("details").at("denominator") == 0,
            "The divisor is zero throughout the stock burn-rate domain");
  });

  suite.run("combined component mass makes the acceleration divisor computable", [&] {
    auto changed = active.data();
    changed["formulas"]["structureMass"] = 0;
    const auto divisor = Json::array({"max", 0, Json::array({"sub", "mass", 90})});
    changed["formulas"]["acceleration"] = Json::array({"div", 1, divisor});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "Component-only mass rules must load");

    const auto control = perf(
        read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json"),
        *loaded.value, schema);
    const auto &performance = control.at("data").at("performance");
    const auto mass = performance.at("currentMass").get<double>();
    require(numerically_equal(performance.at("dryMass").get<double>(), 94.1,
                              *loaded.value) &&
                mass > 90 &&
                numerically_equal(performance.at("acceleration").get<double>(),
                                  1 / (mass - 90), *loaded.value),
            "Wayfarer's combined parts give enough mass for valid acceleration");

    const auto report = perf(canonical_json(blank_blueprint(*loaded.value)),
                             *loaded.value, schema);
    output_unavailable(report, "/performance/scenarios/current/acceleration",
                       "acceleration");
    require(report.at("data").at("performance").at("acceleration") == "n/a" &&
                !has_issue(report, "formula_error"),
            "The same active formula leaves acceleration unavailable on a blank");
  });

  struct BoundedDesign {
    double lower_mass;
    double upper_mass;
    double mass;
    double acceleration;
    const char *part;
  };
  for (const auto &design : {BoundedDesign{0.15, 0.5, 0.30, 1.0 / 0.15, nullptr},
                             BoundedDesign{2.29, 2.31, 2.30, 100, "microReactor"}}) {
    suite.run(design.part ? "two floors and a reactor resolve a bounded acceleration divisor"
                          : "two floors resolve a bounded acceleration divisor", [&] {
      auto changed = active.data();
      const auto divisor = Json::array(
          {"max", 0,
           Json::array({"min", Json::array({"sub", "mass", design.lower_mass}),
                        Json::array({"sub", design.upper_mass, "mass"})})});
      changed["formulas"]["acceleration"] = Json::array({"div", 1, divisor});
      const auto loaded = load_rules(canonical_json(changed), schema);
      require(loaded.ok(), "The bounded divisor must load as real rules");
      auto blueprint = blank_blueprint(*loaded.value);
      check_f20(perf(canonical_json(blueprint), *loaded.value, schema), true);

      auto &deck = blueprint["decks"][0];
      deck["floors"]["0,0"] = true;
      deck["floors"]["1,0"] = true;
      if (design.part) {
        deck["modules"].push_back(
            {{"id", 1}, {"type", design.part}, {"x", 0}, {"y", 0}, {"r", 0}});
        blueprint["nextId"] = 2;
      }
      const auto control = perf(canonical_json(blueprint), *loaded.value, schema);
      const auto &performance = control.at("data").at("performance");
      require(performance.at("currentMass") == design.mass &&
                  numerically_equal(performance.at("acceleration").get<double>(),
                                    design.acceleration, *loaded.value),
              "The design puts the mass inside the interval with a valid divisor");
    });
  }

  constexpr int grid_side = 100;
  constexpr int floor_capacity = grid_side * grid_side;
  for (const int resolving_count : {5'000, floor_capacity, floor_capacity + 1}) {
    suite.run("custom grid with acceleration defined at floor count " +
                  std::to_string(resolving_count),
              [&] {
      auto changed = active.data();
      changed["grid"] = {{"w", grid_side}, {"h", grid_side}};
      changed["limits"]["maxDecks"] = 1;
      auto &formulas = changed["formulas"];
      // Only the floor count determines mass, so a fitted part or a load
      // cannot supply a second witness. The divisor is 1 at exactly one count.
      formulas["structureMass"] = "floorCount";
      formulas["dryMass"] = "structureMass";
      formulas["loadedMass"] = "dryMass";
      const auto divisor = Json::array(
          {"max", 0,
           Json::array({"min", Json::array({"sub", "mass", resolving_count - 1}),
                        Json::array({"sub", resolving_count + 1, "mass"})})});
      formulas["acceleration"] = Json::array({"div", 1, divisor});
      const auto loaded = load_rules(canonical_json(changed), schema);
      require(loaded.ok(), "The custom grid and mass formulas must load");

      auto blueprint = blank_blueprint(*loaded.value);
      const auto report = perf(canonical_json(blueprint), *loaded.value, schema);
      if (resolving_count > floor_capacity) {
        const auto &error = formula_error_at(
            report, "/formulas/acceleration",
            "/performance/scenarios/current/acceleration");
        require(error.at("details").at("denominator") == 0 &&
                    !has_issue(report, "stat_unavailable"),
                "A witness outside the rules' grid capacity keeps the formula invalid");
        return;
      }

      check_f20(report, true);
      auto &floors = blueprint["decks"][0]["floors"];
      for (int i = 0; i < resolving_count; ++i) {
        floors[std::to_string(i % grid_side) + "," +
               std::to_string(i / grid_side)] = true;
      }
      const auto control = perf(canonical_json(blueprint), *loaded.value, schema);
      const auto &performance = control.at("data").at("performance");
      require(performance.at("currentMass") == resolving_count &&
                  performance.at("acceleration") == 1 &&
                  !has_issue(control, "formula_error"),
              "The populated blueprint reaches the sole computable floor count");
    });
  }

  suite.run("zero design mass leaves an acceleration logarithm unavailable", [&] {
    auto changed = active.data();
    changed["formulas"]["acceleration"] =
        Json::array({"div", "thrust", Json::array({"ln", "mass"})});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "An acceleration logarithm must load as real rules");
    auto blueprint = blank_blueprint(*loaded.value);
    const auto report = perf(canonical_json(blueprint), *loaded.value, schema);
    check_f20(report, true);
    const auto &evaluations =
        unavailable_at(report, "/performance/scenarios/current/acceleration")
            .at("details")
            .at("evaluations");
    require(evaluations.size() == 1 &&
                evaluations[0].at("formulaPath") == "/formulas/acceleration/2" &&
                evaluations[0].at("operator") == "ln" &&
                evaluations[0].at("operand") == 0,
            "The unavailable stat must identify the zero-mass logarithm");

    blueprint["decks"][0]["floors"]["0,0"] = true;
    const auto control = perf(canonical_json(blueprint), *loaded.value, schema);
    const auto &performance = control.at("data").at("performance");
    require(performance.at("currentMass") == 0.15 &&
                performance.at("acceleration") == 0,
            "One floor permits the logarithm and numeric zero acceleration");
  });

  suite.run("a divisor that always overflows the quotient remains F10", [&] {
    auto changed = active.data();
    changed["formulas"]["acceleration"] =
        Json::array({"div", 1e308, Json::array({"min", "mass", 0.25})});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "The acceleration division must load as real rules");
    auto blueprint = blank_blueprint(*loaded.value);
    const auto report = perf(canonical_json(blueprint), *loaded.value, schema);
    const auto &error = formula_error_at(
        report, "/formulas/acceleration",
        "/performance/scenarios/current/acceleration");
    require(error.at("details").at("operator") == "div" &&
                error.at("details").at("denominator") == 0,
            "The blank must retain the structured division-by-zero diagnostic");

    blueprint["decks"][0]["floors"]["0,0"] = true;
    const auto control = perf(canonical_json(blueprint), *loaded.value, schema);
    const auto &overflow = formula_error_at(
        control, "/formulas/acceleration",
        "/performance/scenarios/current/acceleration");
    require(overflow.at("message") == "Formula result is not finite.",
            "One floor yields a nonzero divisor and an overflowing quotient");
  });

  suite.run("floor mass cannot resolve a constant zero loaded mass", [&] {
    auto changed = active.data();
    changed["formulas"]["loadedMass"] = 0;
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "A constant loaded mass must load as real rules");
    const auto check = [&](const Json &blueprint) {
      const auto report = perf(canonical_json(blueprint), *loaded.value, schema);
      const auto &error = formula_error_at(
          report, "/formulas/acceleration",
          "/performance/scenarios/current/acceleration");
      require(error.at("details").at("denominator") == 0,
              "Zero loaded mass must retain the division-by-zero diagnostic");
    };
    auto blueprint = blank_blueprint(*loaded.value);
    check(blueprint);
    blueprint["decks"][0]["floors"]["0,0"] = true;
    check(blueprint);
  });

  suite.run("zero start mass leaves deltaV unavailable", [&] {
    auto changed = active.data();
    changed["formulas"]["deltaV"] = Json::array({"div", 1, "startMass"});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "A start-mass division must load as real rules");
    auto blueprint = blank_blueprint(*loaded.value);
    const auto report = perf(canonical_json(blueprint), *loaded.value, schema);
    require(report.at("data").is_object() && !has_issue(report, "formula_error"),
            "Zero start mass keeps the calculated data and marks deltaV n/a");
    output_unavailable(report, "/performance/sublight/deltaV", "deltaV");

    blueprint["decks"][0]["floors"]["0,0"] = true;
    const auto control = perf(canonical_json(blueprint), *loaded.value, schema);
    require(control.at("data").at("performance").at("sublight").at("deltaV")
                    .get<double>() > 0,
            "A floor supplies positive start mass and allows deltaV calculation");
  });

  suite.run("deltaV records both unavailable exhaust velocity and zero end mass", [&] {
    auto changed = active.data();
    changed["formulas"]["deltaV"] =
        Json::array({"div", "exhaustVelocity", "endMass"});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "A composed deltaV division must load as real rules");
    const auto report = perf(canonical_json(blank_blueprint(*loaded.value)),
                             *loaded.value, schema);
    check_f20(report, true);
    const auto &evaluations =
        unavailable_at(report, "/performance/sublight/deltaV")
            .at("details")
            .at("evaluations");
    require(evaluations.size() == 2 &&
                std::any_of(evaluations.begin(), evaluations.end(),
                            [](const Json &evaluation) {
                              return evaluation.at("formulaPath") ==
                                         "/formulas/deltaV/1" &&
                                     evaluation.value("dependency", std::string()) ==
                                         "exhaustVelocity";
                            }) &&
                std::any_of(evaluations.begin(), evaluations.end(),
                            [](const Json &evaluation) {
                              return evaluation.at("formulaPath") == "/formulas/deltaV" &&
                                     evaluation.at("operator") == "div" &&
                                     evaluation.at("denominator") == 0;
                            }),
            "DeltaV must report the dependency and the actual zero divisor");
  });

  suite.run("a second zero of the divisor keeps zero-mass acceleration unavailable",
            [&] {
    auto changed = active.data();
    const auto divisor =
        Json::array({"mul", "mass", Json::array({"sub", "mass", 1})});
    changed["formulas"]["acceleration"] = Json::array({"div", "thrust", divisor});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "The acceleration expression must load as real rules");
    auto blueprint = blank_blueprint(*loaded.value);
    check_f20(perf(canonical_json(blueprint), *loaded.value, schema), true);

    blueprint["decks"][0]["floors"]["0,0"] = true;
    const auto control = perf(canonical_json(blueprint), *loaded.value, schema);
    require(control.at("data").at("performance").at("acceleration") == 0,
            "The one-floor design has a nonzero divisor and numeric zero acceleration");
  });

  suite.run("a deltaV divisor that is always zero for physical masses remains F10", [&] {
    auto changed = active.data();
    const auto divisor =
        Json::array({"max", 0, Json::array({"sub", "endMass", "startMass"})});
    changed["formulas"]["deltaV"] = Json::array({"div", 1, divisor});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "The deltaV expression must load as real rules");
    const auto check = [&](const Json &blueprint) {
      const auto report = perf(canonical_json(blueprint), *loaded.value, schema);
      const auto &error = formula_error_at(
          report, "/formulas/deltaV", "/performance/sublight/deltaV");
      require(error.at("details").at("operator") == "div" &&
                  error.at("details").at("denominator") == 0,
              "F10 identifies the zero divisor for physical start and end masses");
    };
    auto blueprint = blank_blueprint(*loaded.value);
    check(blueprint);
    blueprint["decks"][0]["floors"]["0,0"] = true;
    check(blueprint);
  });

  suite.run("a divisor that is zero at the active mass precision remains F10", [&] {
    auto changed = active.data();
    changed["numeric"]["precision"] = 0;
    const auto divisor = Json::array({"sub", "mass", Json::array({"floor", "mass"})});
    changed["formulas"]["acceleration"] = Json::array({"div", 1, divisor});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "Whole-unit mass precision must load as real rules");
    const auto report = perf(canonical_json(blank_blueprint(*loaded.value)),
                             *loaded.value, schema);
    formula_error_at(report, "/formulas/acceleration",
                     "/performance/scenarios/current/acceleration");
  });

  suite.run("zero end mass leaves deltaV unavailable at positive start mass", [&] {
    auto changed = active.data();
    changed["formulas"]["loadedMass"] = "sublightFuelMass";
    changed["formulas"]["deltaV"] = Json::array({"ln", "endMass"});
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "Loaded mass defined by fuel must load as real rules");
    const auto imported = import_definition(
        read("fixtures/v3/apsis-wren-definition-v3.json"), active, schema);
    require(imported.ok(), "Wren must import with its original rules");
    const auto blueprint = canonical_json(imported.value->definition.at("blueprint"));
    const auto report = perf(blueprint, *loaded.value, schema);
    output_unavailable(report, "/performance/sublight/deltaV", "deltaV");
    const auto &performance = report.at("data").at("performance");
    require(performance.at("currentMass").get<double>() > 0 &&
                performance.at("currentMass") == performance.at("sublightFuelMass"),
            "All of the positive start mass must be fuel");

    const auto divisor =
        Json::array({"max", 0, Json::array({"sub", "endMass", "startMass"})});
    changed["formulas"]["deltaV"] = Json::array({"ln", divisor});
    const auto invalid = load_rules(canonical_json(changed), schema);
    require(invalid.ok(), "The zero logarithm must reach F10 evaluation");
    formula_error_at(perf(blueprint, *invalid.value, schema), "/formulas/deltaV",
                     "/performance/sublight/deltaV");
  });

  struct ScenarioLoad {
    const char *mass_input;
    LoadFractions empty;
    LoadFractions half;
    double half_mass;
  };
  for (const auto &load : {
           ScenarioLoad{"sublightFuelMass", {.sublightFuel = 0},
                        {.sublightFuel = 0.5}, 2},
           ScenarioLoad{"cargoMass", {.cargo = 0}, {.cargo = 0.5}, 10},
           // Wren has two jump charges at 0.25 t per charge. Zero current
           // jump fuel must not hide the positive mass of the loaded scenarios.
           ScenarioLoad{"jumpFuelMass", {.jumpFuel = 0}, {.jumpFuel = 0.5}, 0.25},
       }) {
    suite.run(std::string("Wren keeps zero-mass scenarios with ") +
                  load.mass_input + " as loaded mass", [&] {
      auto changed = active.data();
      changed["formulas"]["loadedMass"] = load.mass_input;
      changed["formulas"]["deltaV"] = 0;
      const auto loaded = load_rules(canonical_json(changed), schema);
      require(loaded.ok(), "Load-dependent mass rules must load");
      const auto source = read("fixtures/v3/apsis-wren-definition-v3.json");

      const auto control = perf(source, *loaded.value, schema, load.half);
      const auto &positive = control.at("data").at("performance");
      require(control.at("pass") == true &&
                  positive.at("currentMass") == load.half_mass &&
                  numerically_equal(positive.at("acceleration").get<double>(),
                                    240 / load.half_mass, *loaded.value) &&
                  numerically_equal(positive.at("range").get<double>(),
                                    100 / load.half_mass, *loaded.value),
              "A positive override gives Wren computable current acceleration and range");
      require(std::none_of(control.at("issues").begin(), control.at("issues").end(),
                           [](const Json &entry) {
                             return entry.at("code") == "stat_unavailable" &&
                                    (entry.at("path") == "/performance/scenarios/current/acceleration" ||
                                     entry.at("path") == "/performance/scenarios/current/range");
                           }),
              "Computable current metrics must not emit F20 warnings");

      const auto report = perf(source, *loaded.value, schema, load.empty);
      require(report.at("pass") == true && !has_issue(report, "formula_error"),
              "An unloaded Wren retains calculated performance");
      const auto &performance = report.at("data").at("performance");
      require(performance.at("currentMass") == 0 &&
                  performance.at("acceleration") == "n/a" &&
                  performance.at("range") == "n/a",
              "The current summaries preserve zero mass and unavailable stats");
      const auto &scenarios = performance.at("scenarios");
      for (const std::string name : {"current", "empty"}) {
        require(scenarios.at(name).at("mass") == 0,
                "The unloaded scenario retains numeric zero mass");
        const auto path = "/performance/scenarios/" + name;
        for (const std::string metric : {"acceleration", "range"}) {
          output_unavailable(report, path + "/" + metric, metric);
          const auto &evaluations =
              unavailable_at(report, path + "/" + metric).at("details").at("evaluations");
          require(evaluations.size() == 1 &&
                      evaluations[0].at("operator") == "div" &&
                      evaluations[0].at("denominator") == 0,
                  "The unavailable scenario metric identifies its zero mass divisor");
        }
      }
      for (const auto *name : {"half", "full"}) {
        const auto &scenario = scenarios.at(name);
        const auto mass = scenario.at("mass").get<double>();
        require(mass == load.half_mass * (std::string_view(name) == "full" ? 2 : 1) &&
                    numerically_equal(scenario.at("acceleration").get<double>(),
                                      240 / mass, *loaded.value) &&
                    numerically_equal(scenario.at("range").get<double>(),
                                      100 / mass, *loaded.value),
                "Loaded scenarios retain their numeric acceleration and range");
      }
    });
  }

  suite.run("fractional jump fuel contributes before whole-unit loaded mass rounding", [&] {
    auto changed = active.data();
    changed["numeric"]["precision"] = 0;
    changed["performance"]["jumpFuelMassPerCharge"] = 0.125;
    changed["formulas"]["loadedMass"] = Json::array({"mul", 8, "jumpFuelMass"});
    changed["formulas"]["deltaV"] = 0;
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "Whole-unit precision and fractional fuel mass must load");
    const auto source = read("fixtures/v3/apsis-wren-definition-v3.json");
    // Wren carries two charges. Even full fuel weighs less than half a ton;
    // rounding that intermediate to whole tons would lose every positive
    // loaded-mass value. Only the final loadedMass is rounded.
    for (const auto fraction : {0.0, 0.5}) {
      const auto report = perf(source, *loaded.value, schema, {.jumpFuel = fraction});
      require(report.at("pass") == true && !has_issue(report, "formula_error"),
              "Zero and positive current loads must both retain the valid scenarios");
      const auto &performance = report.at("data").at("performance");
      require(performance.at("currentMass") == 2 * fraction &&
                  performance.at("scenarios").at("current").at("jumpFuelMass") == 0.25 * fraction,
              "Current mass is rounded only after evaluating the loaded-mass formula");
      for (const auto *name : {"current", "empty", "half", "full"}) {
        const auto scenario_fraction = std::string_view(name) == "current" ? fraction :
            std::string_view(name) == "empty" ? 0.0 :
            std::string_view(name) == "half" ? 0.5 : 1.0;
        const auto &scenario = performance.at("scenarios").at(name);
        const auto mass = 2 * scenario_fraction;
        require(scenario.at("jumpFuelMass") == 0.25 * scenario_fraction &&
                    scenario.at("mass") == mass,
                "Each scenario preserves raw fractional fuel mass and final rounded mass");
        const auto path = "/performance/scenarios/" + std::string(name);
        if (mass == 0) {
          output_unavailable(report, path + "/acceleration", "acceleration");
          output_unavailable(report, path + "/range", "range");
        } else {
          require(scenario.at("acceleration") == 240 / mass &&
                      scenario.at("range") == 100 / mass,
                  "Positive rounded mass yields numeric acceleration and range");
          require(std::none_of(report.at("issues").begin(), report.at("issues").end(),
                              [&](const Json &entry) {
                                return entry.at("code") == "stat_unavailable" &&
                                    (entry.at("path") == path + "/acceleration" ||
                                     entry.at("path") == path + "/range");
                              }),
                  "Computable metrics must not have F20 warnings");
        }
      }
    }
  });

  suite.run("zero mass per jump charge cannot supply a positive loaded mass witness", [&] {
    auto changed = active.data();
    changed["numeric"]["precision"] = 0;
    changed["performance"]["jumpFuelMassPerCharge"] = 0;
    changed["formulas"]["loadedMass"] = Json::array({"mul", 8, "jumpFuelMass"});
    changed["formulas"]["deltaV"] = 0;
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "A zero mass per charge is a legal rule input");
    const auto source = read("fixtures/v3/apsis-wren-definition-v3.json");
    for (const auto fraction : {0.0, 1.0}) {
      const auto report = perf(source, *loaded.value, schema, {.jumpFuel = fraction});
      const auto &error = formula_error_at(
          report, "/formulas/acceleration", "/performance/scenarios/current/acceleration");
      require(error.at("details").at("operator") == "div" &&
                  error.at("details").at("denominator") == 0 &&
                  !has_issue(report, "stat_unavailable"),
              "An always-zero loaded-mass expression remains F10, even with charges loaded");
    }
  });

  suite.run("F20 uses raw fractional cargo before rounding loaded mass", [&] {
    // Wren has 20 cargo units. At full load the cargo mass
    // is 0.25 t, which alone rounds to zero at precision 0.
    // The active loadedMass formula instead scales it to 2 t before rounding.
    auto changed = active.data();
    changed["numeric"]["precision"] = 0;
    changed["performance"]["cargoMassPerUnit"] = 0.0125;
    changed["formulas"]["loadedMass"] =
        Json::array({"mul", "cargoMass", 8});
    changed["formulas"]["deltaV"] = 0;
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "Fractional load rules must load");
    const auto source = read("fixtures/v3/apsis-wren-definition-v3.json");
    const auto report = perf(source, *loaded.value, schema, LoadFractions{.cargo = 0});
    require(report.at("pass") == true && !has_issue(report, "formula_error"),
            "Zero current load remains inspectable with positive loaded masses");
    const auto &data = report.at("data");
    const auto &performance = data.at("performance");
    require(performance == data.at("definition").at("derived").at("performance") &&
                performance.at("currentMass") == 0,
            "The mirrored performance retains zero current mass");
    for (const std::string name : {"current", "empty"}) {
      const auto &scenario = performance.at("scenarios").at(name);
      require(scenario.at("mass") == 0 && scenario.at("cargoMass") == 0,
              "The empty scenario has numeric zero mass and load");
      const auto path = "/performance/scenarios/" + name;
      output_unavailable(report, path + "/acceleration", "acceleration");
      output_unavailable(report, path + "/range", "range");
    }
    for (const std::string name : {"half", "full"}) {
      const double mass = name == "half" ? 1 : 2;
      const auto &scenario = performance.at("scenarios").at(name);
      require(scenario.at("cargoMass") == mass / 8 &&
                  scenario.at("mass") == mass &&
                  scenario.at("acceleration") == 240 / mass &&
                  scenario.at("range") == 100 / mass,
              "Positive scenarios retain the unrounded input and numeric stats");
    }

    // A zero divisor at a genuinely positive mass is not F20, even though
    // zero mass also makes this rule undefined for an empty scenario.
    changed["formulas"]["acceleration"] =
        Json::array({"div", "thrust",
                     Json::array({"mul", "mass",
                                  Json::array({"sub", "mass", 1})})});
    const auto invalid = load_rules(canonical_json(changed), schema);
    require(invalid.ok(), "The composed divisor must reach F10 evaluation");
    const auto error_report = perf(source, *invalid.value, schema, LoadFractions{.cargo = 0.5});
    const auto &error = formula_error_at(
        error_report, "/formulas/acceleration",
        "/performance/scenarios/current/acceleration");
    require(error.at("details").at("operator") == "div" &&
                error.at("details").at("denominator") == 0 &&
                !has_issue(error_report, "stat_unavailable"),
            "A zero divisor at one tonne is a strict formula error");
  });

  suite.run("F20 considers carried load across parent scenarios", [&] {
    // The child (no carried craft) has zero dry mass and one tonne loaded
    // mass. The parent uses that one tonne as its carried load. This makes
    // its current and full mass zero, while empty and half are computable.
    auto changed = active.data();
    changed["formulas"]["dryMass"] = 0;
    changed["formulas"]["loadedMass"] =
        Json::array({"max", 0, Json::array({"sub", 1, "carriedLoadMass"})});
    changed["formulas"]["deltaV"] = 0;
    changed["formulas"]["fuelToDryMassRatio"] = 0;
    const auto loaded = load_rules(canonical_json(changed), schema);
    require(loaded.ok(), "Carried-load-dependent mass rules must load");
    const auto report = perf(
        read("fixtures/v3/apsis-kestrel-tender-definition-v3.json"),
        *loaded.value, schema,
        LoadFractions{.cargo = 0, .jumpFuel = 0, .sublightFuel = 0});
    require(report.at("pass") == true && !has_issue(report, "formula_error"),
            "The zero-mass parent remains inspectable");
    const auto &data = report.at("data");
    const auto &performance = data.at("performance");
    const auto &carried = performance.at("carriedCraft");
    require(carried.size() == 1 &&
                carried[0].at("performance").at("currentMass") == 1 &&
                carried[0].at("performance").at("dryMass") == 0 &&
                performance.at("carriedLoadMass") == 1 &&
                data.at("definition").at("derived").at("currentMass") == 0,
            "Parent overrides retain the child's independently loaded mass");
    for (const std::string name : {"current", "full"}) {
      const auto &scenario = performance.at("scenarios").at(name);
      require(scenario.at("carriedLoadMass") == 1 && scenario.at("mass") == 0,
              "These parent scenarios carry the full child load");
      const auto path = "/performance/scenarios/" + name;
      output_unavailable(report, path + "/acceleration", "acceleration");
      output_unavailable(report, path + "/range", "range");
    }
    for (const std::string name : {"empty", "half"}) {
      const double mass = name == "empty" ? 1 : 0.5;
      const auto &scenario = performance.at("scenarios").at(name);
      require(scenario.at("carriedLoadMass") == 1 - mass &&
                  scenario.at("mass") == mass &&
                  scenario.at("acceleration") == 240 / mass &&
                  scenario.at("range") == 150 / mass,
              "Other parent scenarios retain computable mass and stats");
    }
  });

  // Decisions: Luna, under owner delegation 2026-11-23. Expectations below
  // come from zero material, actual rule operands and the public n/a contract.
  suite.run("N1 literal zero-cell JSON agrees with blank authoring and round trips", [&] {
    auto literal = Json::parse(R"({"schema":"apsis-shipyard-v4","name":"Blank",
      "buildType":"ship","budget":100000,"loads":{"cargo":0,"jumpFuel":1,
      "sublightFuel":1},"decks":[{"name":"Main deck","floors":{},"modules":[]}],
      "nextId":1,"migrationNotes":[]})");
    for (const auto type : {BlankType::ship, BlankType::station}) {
      auto factory = blank_blueprint(active, type);
      literal["name"] = factory.at("name");
      literal["buildType"] = factory.at("buildType");
      require(literal == factory, "Literal zero-cell source must equal the factory source");
      const auto loaded = import_definition(literal.dump(), active, schema);
      require(loaded.ok(), "Explicit zero-cell JSON must import");
      const auto again = import_definition(loaded.value->definition.dump(), active, schema);
      require(again.ok() && again.value->definition == loaded.value->definition,
              "Zero-cell definitions export and reimport without changes");
      const auto report = perf(literal.dump(), active, schema);
      require(report == perf(factory.dump(), active, schema),
              "Literal JSON and blank authoring calculate identically");
      check_f20(report, true);
      const auto &totals = report.at("data").at("definition").at("derived");
      for (const auto *key : {"cost", "floorCount", "structureMass", "componentMass",
                              "dryMass", "currentMass", "cargo", "fuel", "sublightFuel"})
        require(totals.at(key).is_number() && totals.at(key) == 0,
                "Zero material keeps a numeric zero direct total: " + std::string(key));
    }
  });

  suite.run("nonblank real zero-mass geometry uses n/a beyond the blank shape", [&] {
    auto changed = active.data();
    changed["floor"]["mass"] = 0;
    changed["floorMass"] = 0;
    for (auto &part : changed["parts"])
      if (part.at("id") == "cockpit") part["mass"] = 0;
    const auto loaded = load_rules(changed.dump(), schema);
    require(loaded.ok(), "Real replacement rules may assign zero material mass");
    auto source = blank_blueprint(*loaded.value);
    source["decks"][0]["floors"]["3,3"] = true;
    source["decks"][0]["modules"].push_back(
        {{"id",1},{"type","cockpit"},{"x",3},{"y",3},{"r",0}});
    source["nextId"] = 2;
    const auto report = perf(source.dump(), *loaded.value, schema);
    check_f20(report, true);
    require(report.at("data").at("definition").at("blueprint") == source &&
                report.at("data").at("definition").at("derived").at("floorCount") == 1,
            "Actual nonempty floors and modules must survive zero-mass calculation");
    const auto &performance = report.at("data").at("performance");
    require(performance.at("power").at("marginIdle") == -1 &&
                performance.at("underpowered") == true,
            "An idle power shortfall makes this ship underpowered despite "
            "unavailable acceleration");
  });

  suite.run("independently invalid divisions and logarithms remain F10", [&] {
    struct Invalid { const char *formula; Json expression; const char *output; };
    const std::vector<Invalid> invalid{
      {"acceleration", Json::array({"div", "thrust", 0}), "/performance/scenarios/current/acceleration"},
      {"acceleration", Json::array({"div", "thrust", Json::array({"mul", "mass", 0})}),
       "/performance/scenarios/current/acceleration"},
      {"acceleration", Json::array({"div", "thrust",
          Json::array({"sub", Json::array({"mul", "mass", 2}),
                            Json::array({"add", "mass", "mass"})})}),
       "/performance/scenarios/current/acceleration"},
      {"acceleration", Json::array({"ln", Json::array({"mul", "mass", 0})}),
       "/performance/scenarios/current/acceleration"},
      {"acceleration", Json::array({"ln", -1}), "/performance/scenarios/current/acceleration"},
      {"range", Json::array({"div", "rating", 0}), "/performance/scenarios/current/range"},
      {"burnSeconds", Json::array({"div", "fuel", 0}), "/performance/sublight/fullBurnSeconds"},
      {"exhaustVelocity", Json::array({"div", "thrust", 0}), "/performance/sublight/exhaustVelocity"},
      {"deltaV", Json::array({"ln", 0}), "/performance/sublight/deltaV"},
      {"deltaV", Json::array({"ln", -1}), "/performance/sublight/deltaV"},
      {"fuelToDryMassRatio", Json::array({"div", "fuelMass", 0}), "/performance/fuelToDryMassRatio"}};
    for (const auto &test : invalid) {
      auto changed = active.data();
      changed["formulas"][test.formula] = test.expression;
      const auto loaded = load_rules(changed.dump(), schema);
      require(loaded.ok(), "Well-shaped invalid arithmetic must reach F10 evaluation");
      const auto report = perf(blank_blueprint(*loaded.value).dump(), *loaded.value, schema);
      require(report.at("status") == "FAIL" && report.at("pass") == false &&
                  report.at("data").is_null(), "Independently invalid arithmetic must reject calculation");
      bool found = false;
      for (const auto &entry : report.at("issues")) {
        if (entry.at("code") == "formula_error") {
          found = true;
          require(entry.at("path") == "/formulas/" + std::string(test.formula) &&
                      entry.at("severity") == "error" &&
                      entry.at("details").at("outputPath") == test.output,
                  "F10 identifies the actual failed formula and output");
        }
        require(entry.at("code") != "stat_unavailable" || entry.at("path") != test.output,
                "The invalid expression cannot be reclassified as unavailable");
      }
      require(found, "The rejected expression must expose formula_error");
    }
    auto changed = active.data();
    changed["formulas"]["structureMass"] = Json::array({"div", "floorCount", 0});
    const auto loaded = load_rules(changed.dump(), schema);
    require(loaded.ok(), "A well-shaped direct-total formula must load");
    const auto report = perf(blank_blueprint(*loaded.value).dump(), *loaded.value, schema);
    require(report.at("data").is_null() && has_issue(report, "formula_error"),
            "F20 never exempts an invalid direct-total formula");
  });

  suite.run("a blank with positive current mass rejects undefined deltaV", [&] {
    constexpr double current_mass = 3.25;
    auto changed = active.data();
    changed["formulas"]["loadedMass"] = current_mass;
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

  suite.run("valid constant zero formulas remain numeric on a zero-cell design", [&] {
    auto changed = active.data();
    for (const auto *formula : {"acceleration", "range", "burnSeconds",
                                "exhaustVelocity", "deltaV", "fuelToDryMassRatio"})
      changed["formulas"][formula] = 0;
    const auto loaded = load_rules(changed.dump(), schema);
    require(loaded.ok(), "Constant zero formulas are valid real rules");
    const auto report = perf(blank_blueprint(*loaded.value).dump(), *loaded.value, schema);
    require(report.at("data").is_object() && !has_issue(report, "stat_unavailable"),
            "Successfully evaluated zero must not be replaced by n/a");
    const auto &performance = report.at("data").at("performance");
    for (const auto *key : {"acceleration", "range", "fuelToDryMassRatio"})
      require(performance.at(key).is_number() && performance.at(key) == 0,
              "Successful summary arithmetic keeps numeric zero");
    for (const auto *key : {"fullBurnSeconds", "currentBurnSeconds", "exhaustVelocity", "deltaV"})
      require(performance.at("sublight").at(key).is_number() &&
                  performance.at("sublight").at(key) == 0,
              "Successful burn arithmetic keeps numeric zero");
  });

  return suite.finish();
}
