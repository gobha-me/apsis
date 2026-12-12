#include "test_support.hpp"

#include <apsis/shipyard/perf.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace test;

std::string fixture(std::string_view name) {
  return read("fixtures/v3/apsis-" + std::string(name) + "-definition-v3.json");
}

void near(const Json &actual, double expected, const RulesSnapshot &active,
          std::string_view label) {
  require(actual.is_number() && std::isfinite(actual.get<double>()) &&
              std::abs(actual.get<double>() - expected) <=
                  active.data().at("numeric").at("epsilon").get<double>(),
          std::string(label) + ": expected " + std::to_string(expected) +
              ", got " + actual.dump());
}

const Json &finding(const Json &report, std::string_view code) {
  for (const auto &item : report.at("issues"))
    if (item.at("code") == code)
      return item;
  throw std::runtime_error("Missing issue " + std::string(code) + " in " +
                           report.dump());
}

RulesSnapshot replacement(const Json &data, const SchemaSet &schema) {
  auto loaded = load_rules(canonical_json(data), schema);
  require(loaded.ok(), "Replacement rules must load before perf is exercised");
  return std::move(*loaded.value);
}

void rejected_formula(const Json &report) {
  require(report.at("status") == "FAIL" && report.at("pass") == false &&
              report.at("data").is_null(),
          "F10 calculation failures reject with null data");
  const auto &item = finding(report, "formula_error");
  require(item.at("severity") == "error" &&
              item.at("path").get<std::string>().starts_with("/formulas/") &&
              !item.at("message").get<std::string>().empty(),
          "Formula failures identify the active rule and explain the error");
}
} // namespace

int main() {
  const auto schema = schemas();
  const auto active = rules(schema);
  const auto wren = fixture("wren");
  Suite suite;

  suite.run("Wren reports four independent load scenarios", [&] {
    const auto report = perf(wren, active, schema);
    require(report.at("pass") == true, "Wren must evaluate successfully");
    const auto &performance = report.at("data").at("performance");
    const auto &scenarios = performance.at("scenarios");
    require(scenarios.size() == 4, "Current, empty, half and full are present");
    // Approved v4 Wren: 61.8 t dry, 20 cargo, two jump charges (0.25 t
    // each), 4 t sublight fuel, 240 kN thrust and a 1 J drive.
    struct Scenario {
      const char *name;
      double mass;
      double cargo;
      double jump;
      double sublight;
      double charges;
    };
    for (const auto &expected :
         std::array{Scenario{"current", 66.3, 0, 0.5, 4, 2},
                    Scenario{"empty", 61.8, 0, 0, 0, 0},
                    Scenario{"half", 74.05, 10, 0.25, 2, 1},
                    Scenario{"full", 86.3, 20, 0.5, 4, 2}}) {
      const auto &value = scenarios.at(expected.name);
      near(value.at("mass"), expected.mass, active, expected.name);
      near(value.at("cargoMass"), expected.cargo, active, "cargo mass");
      near(value.at("jumpFuelMass"), expected.jump, active, "jump fuel mass");
      near(value.at("sublightFuelMass"), expected.sublight, active,
           "sublight mass");
      near(value.at("jumpCharges"), expected.charges, active, "jump charges");
      require(value.at("jumpCount") == expected.charges,
              "Jump counts compare exactly, without epsilon");
      near(value.at("acceleration"), 240 / 61.8, active,
           "scenario acceleration");
      near(value.at("range"), 100 / 61.8, active, "scenario range");
      require(value.at("power") == performance.at("power"),
              "Loading does not change the installed power modes");
    }
    require(performance.at("currentMass") == scenarios.at("current").at("mass"),
            "The top-level current mass identifies the current scenario");
  });

  suite.run("cargo and each fuel load leave space performance invariant", [&] {
    struct LoadTest {
      const char *name;
      std::optional<double> LoadFractions::*fraction;
      double other_mass;
      double capacity_mass;
    };
    for (const auto &test : std::array{
             LoadTest{"cargo", &LoadFractions::cargo, 4.5, 20},
             LoadTest{"jump fuel", &LoadFractions::jumpFuel, 4, 0.5},
             LoadTest{"sublight fuel", &LoadFractions::sublightFuel, 0.5, 4}}) {
      for (const double fraction : {0.0, 0.5, 1.0}) {
        const auto context = std::string(test.name) + " at " + std::to_string(fraction);
        LoadFractions loads;
        loads.*test.fraction = fraction;
        const auto report = perf(wren, active, schema, loads);
        require(report.at("pass") == true, "The Wren must accept " + context);
        const auto &performance = report.at("data").at("performance");
        near(performance.at("dryMass"), 61.8, active, "Wren dry mass");
        near(performance.at("currentMass"),
             61.8 + test.other_mass + test.capacity_mass * fraction, active,
             "Wren loaded mass with " + context);
        near(performance.at("acceleration"), 240 / 61.8, active,
             "current acceleration with " + context);
        near(performance.at("range"), 100 / 61.8, active,
             "current range with " + context);
      }
    }
  });

  suite.run(
      "optional fractions retain unspecified loads and recompute totals", [&] {
        const auto baseline = perf(wren, active, schema);
        const auto report =
            perf(wren, active, schema, LoadFractions{.cargo = 0.25});
        require(report.at("pass") == true,
                "A valid cargo override is accepted");
        const auto &performance = report.at("data").at("performance");
        require(performance.at("loads") ==
                    Json{{"cargo", 0.25}, {"jumpFuel", 1}, {"sublightFuel", 1}},
                "An omitted override retains that blueprint load");
        near(performance.at("currentMass"), 71.3, active, "overridden mass");
        near(performance.at("cargoMass"), 5, active, "overridden cargo");
        near(report.at("data").at("definition").at("derived").at("currentMass"),
             71.3, active, "recomputed definition mass");
        for (const auto *name : {"empty", "half", "full"})
          require(
              performance.at("scenarios").at(name) == baseline.at("data")
                                                          .at("performance")
                                                          .at("scenarios")
                                                          .at(name),
              "A current-load override leaves the other scenarios independent");

        const auto mixed =
            perf(wren, active, schema,
                 LoadFractions{
                     .cargo = 0.25, .jumpFuel = 0.5, .sublightFuel = 0.25});
        const auto &mixed_perf = mixed.at("data").at("performance");
        near(mixed_perf.at("currentMass"), 68.05, active, "mixed load mass");
        require(mixed_perf.at("jump").at("currentJumps") == 1,
                "The mixed load has exactly one current jump");
        near(mixed_perf.at("sublight").at("currentBurnSeconds"), 125, active,
             "mixed load burn duration");
        near(mixed_perf.at("sublight").at("fullBurnSeconds"), 500, active,
             "full burn duration remains capacity-based");
      });

  suite.run("scenario fractions come from the active rules", [&] {
    auto data = active.data();
    data["performance"]["scenarioFractions"] =
        Json{{"empty", 0.1}, {"half", 0.4}, {"full", 0.9}};
    const auto changed = replacement(data, schema);
    const auto report = perf(wren, changed, schema);
    require(report.at("pass") == true, "Valid scenario policies are accepted");
    const auto &scenarios = report.at("data").at("performance").at("scenarios");
    near(scenarios.at("empty").at("mass"), 64.25, changed, "active empty");
    near(scenarios.at("half").at("mass"), 71.6, changed, "active half");
    near(scenarios.at("full").at("mass"), 83.85, changed, "active full");
    near(scenarios.at("current").at("mass"), 66.3, changed,
         "current retains blueprint loads");
  });

  suite.run(
      "load overrides enforce exact bounds and reject nonfinite values", [&] {
        for (const double value :
             {-0.0000001, 1.0000001, std::numeric_limits<double>::infinity(),
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::quiet_NaN()}) {
          for (int field = 0; field < 3; ++field) {
            LoadFractions loads;
            if (field == 0)
              loads.cargo = value;
            else if (field == 1)
              loads.jumpFuel = value;
            else
              loads.sublightFuel = value;
            const auto report = perf(wren, active, schema, loads);
            require(report.at("pass") == false && report.at("data").is_null(),
                    "Invalid loads reject before calculation; epsilon is not "
                    "an input tolerance");
            const auto &item = finding(report, "invalid_load");
            const auto *key = field == 0   ? "cargo"
                              : field == 1 ? "jumpFuel"
                                           : "sublightFuel";
            require(item.at("severity") == "error" &&
                        item.at("path") == std::string("/loads/") + key,
                    "Invalid loads identify the offending public option");
          }
        }
        for (const double value : {0.0, 1.0})
          require(perf(wren, active, schema,
                       LoadFractions{.cargo = value,
                                     .jumpFuel = value,
                                     .sublightFuel = value})
                          .at("pass") == true,
                  "Both fraction endpoints are accepted");
      });

  suite.run("readiness and theoretical range remain distinct", [&] {
    const auto fueled = perf(wren, active, schema);
    require(fueled.at("data").at("ready") == true &&
                fueled.at("data").at("jumpReady") == true,
            "A valid powered and fueled Wren is ready to jump");
    const auto unfueled =
        perf(wren, active, schema, LoadFractions{.jumpFuel = 0});
    const auto &data = unfueled.at("data");
    require(unfueled.at("pass") == true && data.at("ready") == true &&
                data.at("jumpReady") == false &&
                data.at("performance").at("range").get<double>() > 0,
            "A warning about no loaded jump fuel preserves readiness and "
            "theoretical range");
    require(finding(unfueled, "no_jump_fuel").at("severity") == "warning",
            "Shipped perf severity is nonblocking warning");
    const auto no_drive = perf(fixture("skiff"), active, schema);
    require(no_drive.at("data").at("ready") == true &&
                no_drive.at("data").at("jumpReady") == false,
            "A ready local craft without a drive cannot jump");
    near(no_drive.at("data").at("performance").at("range"), 0, active,
         "no-drive range is a legitimate zero");
  });

  suite.run("jump readiness requires the active cost in loaded charges", [&] {
    auto authored = active.data();
    authored["formulas"]["jumpCount"] = 1;
    authored["performance"]["jumpFuelPerJump"] = 2;
    const auto epsilon =
        active.data().at("numeric").at("epsilon").get<double>();
    struct FuelCase {
      double charges;
      double tolerance;
      bool enough_fuel;
    };
    for (const auto [charges, tolerance, enough_fuel] :
         std::array{FuelCase{0, epsilon, false}, FuelCase{1, epsilon, false},
                    FuelCase{2, epsilon, true}, FuelCase{1.5, 0.5, true},
                    FuelCase{0, 2, false}}) {
      authored["numeric"]["epsilon"] = tolerance;
      const auto policy = replacement(authored, schema);
      const auto report =
          perf(wren, policy, schema, LoadFractions{.jumpFuel = charges / 2.0});
      const auto &data = report.at("data");
      const auto &jump = data.at("performance").at("jump");
      require(report.at("pass") == true && data.at("ready") == true &&
                  jump.at("current") == charges && jump.at("currentJumps") == 1,
              "Wren stays ready and reports the authored jump count at each "
              "load");
      const auto &issues = report.at("issues");
      const bool warns =
          std::any_of(issues.begin(), issues.end(), [](const Json &item) {
            return item.at("code") == "no_jump_fuel" &&
                   item.at("severity") == "warning";
          });
      require(warns == !enough_fuel && data.at("jumpReady") == enough_fuel &&
                  data.at("definition").at("validation").at("jumpReady") ==
                      enough_fuel,
              "Jump readiness must agree with loaded fuel availability at " +
                  std::to_string(charges) + " charges with epsilon " +
                  std::to_string(tolerance));
    }
  });

  suite.run("active perf error severity fails an otherwise valid ship", [&] {
    auto data = active.data();
    data["validation"]["checks"]["no_jump_fuel"]["severity"] = "error";
    const auto changed = replacement(data, schema);
    const auto report =
        perf(wren, changed, schema, LoadFractions{.jumpFuel = 0});
    require(report.at("pass") == false && report.at("status") == "FAIL" &&
                report.at("data").at("structuralPass") == true &&
                report.at("data").at("ready") == false &&
                report.at("data").at("jumpReady") == false,
            "Rule-defined perf errors fail readiness without reclassifying "
            "structure");
    const auto &item = finding(report, "no_jump_fuel");
    require(item.at("severity") == "error" &&
                item.at("details").at("rule") ==
                    "/validation/checks/no_jump_fuel",
            "The finding identifies the active severity rule");
  });

  suite.run("non-F20 division and invalid logarithm reject clearly", [&] {
    for (const auto &formula :
         {Json::array({"div", "thrust", 0}), Json::array({"ln", -1})}) {
      auto data = active.data();
      data["formulas"]["acceleration"] = formula;
      const auto changed = replacement(data, schema);
      rejected_formula(perf(wren, changed, schema));
    }
  });

  suite.run("positive loaded mass cannot mask zero dry mass in space", [&] {
    auto data = active.data();
    data["formulas"]["dryMass"] = 0;
    const auto check = [&](const RulesSnapshot &policy,
                           const std::vector<std::string> &unavailable,
                           const std::vector<std::string> &computed) {
      const auto imported = import_definition(wren, policy, schema);
      require(imported.ok() &&
                  imported.value->definition.at("derived").at("dryMass") == 0 &&
                  imported.value->definition.at("derived").at("currentMass") > 0,
              "The fitted Wren still carries fuel under the zero dry-mass rule");
      const auto report = perf(wren, policy, schema);
      // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
      require(report.at("data").is_object() &&
                  std::none_of(report.at("issues").begin(),
                               report.at("issues").end(),
                               [](const Json &item) {
                                 return item.at("code") == "formula_error";
                               }),
              "Zero dry mass makes space statistics unavailable, not invalid");
      const auto &performance = report.at("data").at("performance");
      for (const auto *scenario : {"current", "empty", "half", "full"}) {
        const auto &values = performance.at("scenarios").at(scenario);
        for (const auto &metric : unavailable) {
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          require(values.at(metric) == "n/a",
                  "Zero dry mass space metric is exactly n/a: " + metric);
          const auto path = "/performance/scenarios/" + std::string(scenario) +
                            "/" + metric;
          const auto warning = std::find_if(
              report.at("issues").begin(), report.at("issues").end(),
              [&](const Json &item) {
                return item.at("code") == "stat_unavailable" &&
                       item.at("path") == path;
              });
          require(warning != report.at("issues").end() &&
                      warning->at("severity") == "warning" &&
                      warning->at("details").at("evaluations").size() == 1 &&
                      warning->at("details").at("evaluations")[0].at(
                          "formulaPath") == "/formulas/" + metric &&
                      warning->at("details").at("evaluations")[0].at(
                          "denominator") == 0,
                  "The space metric reports its own zero-mass division: " +
                      path);
        }
        for (const auto &metric : computed)
          require(values.at(metric).is_number(),
                  "The thrust-only control stays numeric: " + metric);
      }
      require(performance.at("scenarios").at("current").at("mass").get<double>() > 0,
              "Positive loaded current mass does not mask zero dry mass");
      for (const auto &metric : unavailable)
        require(performance.at(metric) == "n/a",
                "Current-scenario copy is n/a: " + metric);
    };
    check(replacement(data, schema), {"acceleration", "range"}, {});
    data["formulas"]["acceleration"] = "thrust";
    check(replacement(data, schema), {"range"}, {"acceleration"});
  });

  suite.run("an F20 operand does not hide an independent formula failure", [&] {
    auto data = active.data();
    data["formulas"]["acceleration"] =
        Json::array({"add", Json::array({"div", "thrust", "mass"}),
                     Json::array({"div", 1, 0})});
    const auto changed = replacement(data, schema);
    const auto report =
        perf(canonical_json(blank_blueprint(changed)), changed, schema);
    rejected_formula(report);
    require(finding(report, "formula_error").at("path") ==
                "/formulas/acceleration/2",
            "The independent non-F20 zero divisor remains an error");
  });

  suite.run("a computed zero divisor fails beside an F20 numerator", [&] {
    auto data = active.data();
    const auto pending_mass_division = Json::array({"div", "thrust", "mass"});
    const auto zero = Json::array({"sub", "thrust", "thrust"});
    const auto source = canonical_json(blank());
    data["formulas"]["acceleration"] =
        Json::array({"div", pending_mass_division, zero});
    const auto changed = replacement(data, schema);
    const auto report = perf(source, changed, schema);
    rejected_formula(report);
    const auto &item = finding(report, "formula_error");
    const auto &details = item.at("details");
    require(item.at("path") == "/formulas/acceleration" &&
                details.at("operator") == "div" &&
                details.at("denominator") == 0 &&
                details.at("outputPath") ==
                    "/performance/scenarios/current/acceleration",
            "The outer division reports the independently evaluated zero");

    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    // Swapped: 0 / (thrust / mass). On a blank, thrust is 0, so the divisor
    // is zero for every admissible mass. That is an independent F10 failure,
    // not an unavailable statistic.
    data["formulas"]["acceleration"] =
        Json::array({"div", zero, pending_mass_division});
    const auto swapped_rules = replacement(data, schema);
    const auto swapped = perf(source, swapped_rules, schema);
    rejected_formula(swapped);
    const auto &swapped_error = finding(swapped, "formula_error");
    require(std::none_of(swapped.at("issues").begin(),
                         swapped.at("issues").end(),
                         [](const Json &entry) {
                           return entry.at("code") == "stat_unavailable" &&
                                  entry.at("path") ==
                                      "/performance/scenarios/current/"
                                      "acceleration";
                         }) &&
                std::any_of(swapped.at("issues").begin(),
                            swapped.at("issues").end(),
                            [](const Json &entry) {
                              return entry.at("code") == "formula_error" &&
                                     entry.at("path") ==
                                         "/formulas/acceleration" &&
                                     entry.at("details").at("operator") ==
                                         "div" &&
                                     entry.at("details").at("denominator") ==
                                         0 &&
                                     entry.at("details").at("outputPath") ==
                                         "/performance/scenarios/current/"
                                         "acceleration";
                            }),
            "A divisor equivalent to zero for every mass is F10: " +
                swapped_error.dump());

    // A divisor 1 / mass whose zero really depends on the zero mass: some
    // admissible mass makes it nonzero, so acceleration is n/a.
    data["formulas"]["acceleration"] =
        Json::array({"div", zero, Json::array({"div", 1, "mass"})});
    const auto dependent_rules = replacement(data, schema);
    const auto dependent = perf(source, dependent_rules, schema);
    require(dependent.at("data").is_object() &&
                std::none_of(dependent.at("issues").begin(),
                             dependent.at("issues").end(),
                             [](const Json &entry) {
                               return entry.at("code") == "formula_error";
                             }),
            "A mass-dependent divisor leaves the design inspectable");
    require(dependent.at("data").at("performance").at("acceleration") == "n/a",
            "The mass-dependent divisor makes acceleration n/a");
    const auto &issues = dependent.at("issues");
    require(
        std::any_of(issues.begin(), issues.end(),
                    [](const Json &entry) {
                      return entry.at("code") == "stat_unavailable" &&
                             entry.at("path") ==
                                 "/performance/scenarios/current/acceleration" &&
                             entry.at("details").at("evaluations").size() == 1 &&
                             entry.at("details").at("evaluations")[0].at(
                                 "formulaPath") == "/formulas/acceleration/2";
                    }),
        "The unavailable diagnostic identifies the inner mass division");
  });

  suite.run(
      "parent load overrides preserve carried craft loads and diagnostics",
      [&] {
        const auto report =
            perf(fixture("kestrel-tender"), active, schema,
                 LoadFractions{.cargo = 0, .jumpFuel = 0, .sublightFuel = 0});
        require(report.at("pass") == true, "Valid carrier remains inspectable");
        const auto &performance = report.at("data").at("performance");
        const auto &carried = performance.at("carriedCraft");
        require(carried.size() == 1 && carried[0].at("moduleId") == 22 &&
                    carried[0].at("name") == "Skiff",
                "Recursive performance identifies the carried craft");
        near(performance.at("currentMass"), 129.45, active,
             "unloaded parent retains child load mass");
        near(performance.at("carriedLoadMass"), 0.5, active,
             "parent override does not empty child fuel");
        near(performance.at("acceleration"), 240 / 128.95, active,
             "carrier acceleration includes carried dry mass");
        near(performance.at("range"), 150 / 128.95, active,
             "carrier range includes carried dry mass");
        const auto &child = carried[0].at("performance");
        near(child.at("currentMass"), 8.75, active, "child current mass");
        near(child.at("acceleration"), 18 / 8.25, active,
             "child acceleration uses its own dry mass");
        near(child.at("sublight").at("currentBurnSeconds"), 500, active,
             "child fuel is still full");
        const auto &item = finding(report, "no_cargo");
        require(item.at("severity") == "warning" &&
                    item.at("path") ==
                        "/performance/carriedCraft/0/performance" &&
                    item.at("details").at("childBlueprintPath") ==
                        "/blueprint/decks/1/modules/10/craft",
                "Nested diagnostics retain severity and blueprint/output "
                "locations");
      });

  suite.run("carried hold performance counts actual mezzanine floors", [&] {
    const auto imported =
        import_definition(fixture("kestrel-tender"), active, schema);
    require(imported.ok(), "The Kestrel fixture must import with active rules");
    auto carrier = imported.value->definition.at("blueprint");
    auto &berth = carrier.at("decks").at(1).at("modules").at(10);
    require(berth.at("id") == 22 && berth.at("craft").at("name") == "Skiff",
            "The fixture must have the Skiff in berth 22");
    auto &skiff = berth.at("craft");
    const auto ladder_id = skiff.at("nextId").get<int>();
    skiff.at("decks").at(0).at("modules").push_back(
        {{"id", ladder_id}, {"type", "ladder"}, {"x", 13}, {"y", 10}, {"r", 0}});

    Json mezzanine = Json::object();
    for (int x = 12; x <= 14; ++x)
      for (int y = 8; y <= 12; ++y)
        mezzanine[std::to_string(x) + "," + std::to_string(y)] = true;
    mezzanine.erase("14,9");
    skiff.at("decks").push_back(
        {{"name", "Cargo mezzanine"},
         {"floors", mezzanine},
         {"modules", Json::array({{{"id", ladder_id + 1}, {"type", "ladder"},
                                   {"x", 13}, {"y", 10}, {"r", 0}},
                                  {{"id", ladder_id + 2}, {"type", "cargo"},
                                   {"x", 12}, {"y", 11}, {"r", 1}}})}});
    skiff["nextId"] = ladder_id + 3;
    skiff["holds"] = Json::array({{{"x", 13}, {"y", 9}, {"w", 2}, {"h", 2},
                                    {"firstDeck", 0}, {"lastDeck", 1}}});
    skiff.at("loads").at("cargo") = 0.5;
    skiff.at("loads").at("sublightFuel") = 0.5;

    const LoadFractions parent_override{.cargo = 0.75};
    // Fixed geometry adds 14 floor cells, two ladders and one cargo module
    // to the stock Skiff: 14 * 0.15 + 2 * 0.2 + 3 = 5.5 t of dry mass.
    constexpr double child_dry = 8.25 + 5.5;
    constexpr double parent_dry = 128.95 + 5.5;
    for (const double fraction : {0.0, 0.5, 1.0}) {
      skiff.at("loads").at("cargo") = fraction;
      skiff.at("loads").at("sublightFuel") = fraction;
      const auto loaded = perf(carrier.dump(), active, schema, parent_override);
      require(loaded.at("pass") == true, "Authored child loads must be valid");
      const auto &performance = loaded.at("data").at("performance");
      const auto &child = performance.at("carriedCraft").at(0).at("performance");
      const double child_load = (10 + 0.5) * fraction;
      near(child.at("dryMass"), child_dry, active, "fixed child dry mass");
      near(performance.at("dryMass"), parent_dry, active, "fixed carrier dry mass");
      near(child.at("currentMass"), child_dry + child_load, active,
           "authored child loaded mass");
      near(performance.at("carriedLoadMass"), child_load, active,
           "carrier reports the authored child load");
      // Parent cargo is 75% of 50 t; jump and sublight fuel remain full.
      near(performance.at("currentMass"), parent_dry + 37.5 + 1 + 4 + child_load,
           active, "carrier loaded mass changes with child loads");
      for (const char *name : {"current", "empty", "half", "full"}) {
        const auto &parent_scenario = performance.at("scenarios").at(name);
        const auto &child_scenario = child.at("scenarios").at(name);
        near(parent_scenario.at("range"), 150 / parent_dry, active,
             "carrier range excludes all load mass");
        near(parent_scenario.at("acceleration"), 240 / parent_dry, active,
             "carrier space acceleration excludes all load mass");
        near(child_scenario.at("acceleration"), 18 / child_dry, active,
             "child space acceleration excludes all load mass");
      }
    }
    skiff.at("loads").at("cargo") = 0.5;
    skiff.at("loads").at("sublightFuel") = 0.5;
    const auto before = perf(carrier.dump(), active, schema, parent_override);
    auto &upper_floors = skiff.at("decks").at(1).at("floors");
    upper_floors.erase("14,10");
    const auto after = perf(carrier.dump(), active, schema, parent_override);
    for (const Json *report : {&before, &after}) {
      const auto &data = report->at("data");
      require(report->at("pass") == true && data.at("structuralPass") == true,
              "The carried hold must have a usable ladder and an open column: " +
                  report->at("issues").dump());
      const auto &definition = data.at("definition");
      const auto &blueprint = definition.at("blueprint");
      const auto &normalized =
          blueprint.at("decks").at(1).at("modules").at(10).at("craft");
      require(blueprint.at("loads").at("cargo") == 0.75 &&
                  normalized.at("holds") == skiff.at("holds") &&
                  normalized.at("loads") == skiff.at("loads"),
              "The parent load override preserves the child's hold and loads");
      const auto &performance = data.at("performance");
      const auto &child = performance.at("carriedCraft").at(0).at("performance");
      near(child.at("cargoMass"), 5.0, active, "one half-loaded cargo module");
      near(child.at("sublightFuelMass"), 0.25, active, "child propellant");
      near(performance.at("carriedLoadMass"), 5.25, active,
           "parent counts the child's cargo and propellant once");
    }
    const auto &before_totals = before.at("data").at("definition").at("derived");
    const auto &after_totals = after.at("data").at("definition").at("derived");
    const auto &floor = active.data().at("floor");
    for (const char *key : {"dryMass", "currentMass"}) {
      near(after_totals.at(key),
           before_totals.at(key).get<double>() - floor.at("mass").get<double>(),
           active, key);
      const auto &before_child = before_totals.at("carriedCraft").at(0);
      const auto &after_child = after_totals.at("carriedCraft").at(0);
      near(after_child.at(key),
           before_child.at(key).get<double>() - floor.at("mass").get<double>(),
           active, key);
    }
    for (const char *key : {"cost", "carriedCost"})
      near(after_totals.at(key),
           before_totals.at(key).get<double>() - floor.at("cost").get<double>(),
           active, key);

    upper_floors["14,9"] = true;
    upper_floors["14,10"] = true;
    auto warning_rules = active.data();
    warning_rules["validation"]["checks"]["invalid_blueprint"]["severity"] =
        "warning";
    const auto warning = replacement(warning_rules, schema);
    const auto sealed = perf(carrier.dump(), warning, schema, parent_override);
    const auto &data = sealed.at("data");
    require(sealed.at("status") == "FAIL" && sealed.at("pass") == false &&
                data.is_object() && data.at("structuralPass") == false &&
                data.at("ready") == false &&
                data.at("performance").at("carriedCraft").size() == 1,
            "A sealed carried hold fails readiness while totals stay inspectable");
    const auto &issues = sealed.at("issues");
    require(std::none_of(issues.begin(), issues.end(), [](const Json &item) {
              return item.at("severity") == "error";
            }),
            "The hold warning must block readiness without another error");
    const auto &item = finding(sealed, "hold_open_column");
    require(item.at("severity") == "warning" &&
                item.at("path") == "/blueprint/decks/1/modules/10/craft/holds/0" &&
                !item.at("message").get<std::string>().empty(),
            "Performance preserves the configured severity and nested hold path");
  });

  suite.run("a child-specific F10 failure rejects the containing design", [&] {
    auto data = active.data();
    // Kestrel's 0.008 t/s engines have a valid denominator; Skiff's
    // 0.001 t/s engine makes this active formula undefined only in the child.
    data["formulas"]["burnSeconds"] =
        Json::array({"div", "fuel", Json::array({"sub", "burnRate", 0.001})});
    const auto changed = replacement(data, schema);
    const auto report = perf(fixture("kestrel-tender"), changed, schema);
    rejected_formula(report);
    const auto &item = finding(report, "formula_error");
    require(item.at("details").at("outputPath") ==
                    "/performance/carriedCraft/0/performance/sublight/"
                    "fullBurnSeconds" &&
                item.at("details").at("childBlueprintPath") ==
                    "/blueprint/decks/1/modules/10/craft",
            "A child formula error identifies the child rather than silently "
            "succeeding");
  });

  suite.run("a migrated carried craft stays within the source byte limit", [&] {
    const auto deck = Json{
        {"name", "D"}, {"floors", Json::object()}, {"modules", Json::array()}};
    const auto craft = Json{{"schema", "apsis-shipyard-v3"},
                            {"name", "C"},
                            {"budget", 0},
                            {"decks", Json::array({deck})},
                            {"nextId", 1}};
    auto carrier = craft;
    carrier["name"] = "P";
    carrier["nextId"] = 2;
    carrier["decks"][0]["modules"].push_back({{"id", 1},
                                              {"type", "shuttleDock"},
                                              {"x", 0},
                                              {"y", 0},
                                              {"r", 0},
                                              {"craft", craft}});
    const auto source = canonical_json(carrier);
    require(source.size() == 278, "The original v3 carrier fits 278 bytes");
    const InputLimits limits{.maxBytes = source.size()};
    const auto imported = import_definition(source, active, schema, limits);
    require(imported.ok(), "Import accepts the exact caller-supplied byte cap");
    const auto &normalized = imported.value->definition.at("blueprint");
    require(canonical_json(
                normalized.at("decks").at(0).at("modules").at(0).at("craft"))
                    .size() > limits.maxBytes,
            "Normalizing the child expands it beyond the original byte cap");

    const auto ordinary = perf(source, active, schema);
    require(
        ordinary.at("data").is_object() &&
            ordinary.at("data").at("performance").at("carriedCraft").size() ==
                1,
        "The carrier and child are inspectable with ordinary limits");
    require(perf(source, active, schema, {}, limits) == ordinary,
            "The source cap must not be reapplied to normalized craft");
    const auto over_limit = perf(source, active, schema, {},
                                 InputLimits{.maxBytes = source.size() - 1});
    require(over_limit.at("data").is_null() &&
                finding(over_limit, "resource_limit").at("severity") == "error",
            "The source itself remains subject to the byte cap");
  });

  suite.run("a carried direct-total failure identifies the craft", [&] {
    auto data = active.data();
    data["formulas"]["loadedMass"] =
        Json::array({"div", "dryMass", Json::array({"sub", "dryMass", 8.25})});
    const auto changed = replacement(data, schema);
    const auto source = fixture("kestrel-tender");
    const auto imported = import_definition(source, changed, schema);
    require(!imported.ok(),
            "Skiff's 8.25 t dry mass makes loadedMass undefined");
    const auto report = perf(source, changed, schema);
    rejected_formula(report);
    const auto &item = finding(report, "formula_error");
    require(item.at("path") == "/formulas/loadedMass" &&
                item.at("details").at("operator") == "div" &&
                item.at("details").at("denominator") == 0 &&
                item.at("details").value("childBlueprintPath", "") ==
                    "/blueprint/decks/1/modules/10/craft",
            "The direct-total error retains both formula and craft locations");
    require(item == finding(Json{{"issues", imported.issues}}, "formula_error"),
            "Standalone import exposes the same carried formula error");
  });

  return suite.finish();
}
