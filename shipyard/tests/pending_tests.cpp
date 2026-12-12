#include "dock_test_support.hpp"

#include <apsis/shipyard/perf.hpp>

#include <set>
#include <vector>

namespace {
using namespace test;

const Json &find_issue(const Json &report, std::string_view code) {
  for (const auto &item : report.at("issues"))
    if (item.at("code") == code)
      return item;
  throw std::runtime_error("Missing issue: " + std::string(code) + " in " +
                           report.dump());
}

bool has_issue(const Json &report, std::string_view code) {
  return std::any_of(report.at("issues").begin(), report.at("issues").end(),
                     [&](const Json &item) { return item.at("code") == code; });
}

Json imported(std::string_view name, const RulesSnapshot &active,
              const SchemaSet &schema) {
  const auto result = import_definition(
      read("fixtures/v3/apsis-" + std::string(name) + "-definition-v3.json"),
      active, schema);
  require(result.ok(), "Canonical input must import before validation");
  return result.value->definition;
}

void no_pending_holds(const Json &report) {
  for (const auto *finding : {"F11", "F12", "F13", "F14", "F15", "F16", "F17"})
    require(!has_issue(report, "pending_" + std::string(finding)),
            "Luna, under owner delegation 2026-11-23: holds are decided");
}

void no_excluded_values(const Json &derived) {
  static const std::set<std::string> excluded{"acceleration",
                                              "range",
                                              "burnSeconds",
                                              "fullBurnSeconds",
                                              "currentBurnSeconds",
                                              "exhaustVelocity",
                                              "deltaV",
                                              "fuelToDryMassRatio"};
  if (derived.is_object()) {
    for (auto it = derived.begin(); it != derived.end(); ++it) {
      require(!excluded.contains(it.key()),
              "F20 must omit excluded derived values, including stand-ins: " +
                  it.key());
      no_excluded_values(it.value());
    }
  } else if (derived.is_array()) {
    for (const auto &value : derived)
      no_excluded_values(value);
  }
}

// C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
// Former pending_f20(report, zero_mass) required an import-time pending_F20
// inventory. Structural reports now carry no performance availability at all:
// unavailable statistics are reported only by perf() as stat_unavailable.
// The nonblocking pending_performance pointer and the absence of formula
// rejections remain required.
void performance_separated(const Json &report) {
  for (const auto *code : {"pending_F20", "stat_unavailable", "formula_error",
                           "nonfinite_total"})
    require(!has_issue(report, code),
            std::string("Structural reports carry no performance result: ") +
                code);
  const auto &item = find_issue(report, "pending_performance");
  require(item.at("severity") == "warning" &&
              item.at("details") == Json{{"issue", 51}},
          "Structural reports point to perf() without an F20 inventory");
}

void port_alignment_rejected(const Json &report) {
  require(report.at("status") == "FAIL" && report.at("pass") == false &&
              report.at("data").at("pending") == false,
          "Canonical visitor deck0 cannot align with the selected host deck1");
  const auto &checks = report.at("data").at("checks");
  for (const auto *check : {"a", "b", "d"})
    require(checks.at(check).at("enabled") == true &&
                checks.at(check).at("status") == "PASS",
            "Structural, reachability and approach checks still pass: " +
                std::string(check));
  require(checks.at("c").at("enabled") == true &&
              checks.at("c").at("status") == "FAIL" &&
              checks.at("c").at("details").at("sameDeckExteriorCount") == 0 &&
              checks.at("c").at("details").at("alignedAirlockCount") == 0,
          "Wrong-deck compatible candidates fail decided alignment");
  const auto &issue = find_issue(report, "dock_no_matching_airlock");
  require(issue.at("severity") == "error" &&
              issue.at("path") == "/visitor/blueprint/decks" &&
              issue.at("details").at("check") == "c" &&
              issue.at("details").at("targetKind") == "port" &&
              issue.at("details").at("sameDeck") == true &&
              issue.at("details").at("singleAxis") == true &&
              issue.at("details").at("distanceMetric") == "manhattan" &&
              !has_issue(report, "pending_F21"),
          "Alignment failure retains a precise resolved diagnostic");
  for (const auto &item : report.at("issues"))
    require(item.at("severity") != "error" ||
                item.at("code") == "dock_no_matching_airlock",
            "The wrong-deck alignment is the only settled fault");
  require(!report.at("data").contains("hangar") &&
              report.at("data").at("target").size() == 4,
          "Port data must not acquire hangar size limits");
}

Json module(std::uint64_t id, std::string_view type, int x, int y,
            int rotation) {
  return {{"id", id}, {"type", type}, {"x", x}, {"y", y}, {"r", rotation}};
}

RulesSnapshot rotation_only_hangar(const RulesSnapshot &active,
                                   const SchemaSet &schema) {
  auto changed = active.data();
  // Wren is 20x34 m. A real rules snapshot with a 34x20 m hangar isolates
  // the decided cardinal rotation case; default 10x18 m definite oversize is covered
  // separately in dock_regression_tests.cpp with a required size error.
  for (auto &part : changed["parts"])
    if (part.at("id") == "stationHangar") {
      part["docking"]["maxWidthM"] = 34;
      part["docking"]["maxLengthM"] = 20;
    }
  auto loaded = load_rules(changed.dump(), schema);
  require(loaded.ok(), "Rotation-only hangar rules must load publicly");
  return std::move(*loaded.value);
}
} // namespace

int main() {
  const auto schema = schemas();
  const auto active = rules(schema);
  const auto host = imported("wayfarer-anchorage", active, schema);
  const auto wren = imported("wren", active, schema);
  Suite suite;

  suite.run("empty holds preserve direct, wrapped and docking floor faults", [&] {
    auto blueprint = wren.at("blueprint");
    blueprint["holds"] = Json::array();
    const auto empty = validate(blueprint.dump(), active, schema);
    require(empty.at("pass") == true, "Empty holds are an accepted no-op");
    no_pending_holds(empty);
    blueprint["decks"][0]["floors"].erase("12,3");
    const auto direct = validate(blueprint.dump(), active, schema);
    require(!direct.at("data").is_null() && has_issue(direct, "missing_floor"),
            "Empty metadata must not excuse a real module support floor");
    no_pending_holds(direct);
    auto wrapped = wren;
    wrapped["blueprint"] = blueprint;
    const auto checked = validate(wrapped.dump(), active, schema);
    require(checked.at("issues") == direct.at("issues"),
            "Wrapped and direct floor faults remain identical");
    const auto docked = dock(host.dump(), 1, 14, wrapped.dump(), active, schema);
    require(has_issue(docked, "missing_floor") && !docked.at("data").is_null(),
            "Visitor floor faults still reach real docking structure checks");
    no_pending_holds(docked);
    auto host_request = host;
    host_request["blueprint"]["holds"] = Json::array();
    const auto host_checked = dock(host_request.dump(), 1, 14, wren.dump(), active, schema);
    require(host_checked.at("issues") == dock(host.dump(), 1, 14, wren.dump(), active, schema).at("issues"),
            "An empty host hold list adds no docking finding");
    no_pending_holds(host_checked);
  });

  suite.run("empty holds on both docking inputs preserve control and decided endpoints", [&] {
    auto host_request = host;
    host_request["blueprint"]["holds"] = Json::array();
    auto visitor_request = wren;
    visitor_request["blueprint"]["holds"] = Json::array();
    const auto control = dock(host.dump(), 1, 14, wren.dump(), active, schema);
    const auto report = dock(host_request.dump(), 1, 14,
                             visitor_request.dump(), active, schema);
    // Luna, under owner delegation 2026-11-23: empty declarations are no-ops.
    require(report == control && report.at("data").is_object(),
            "Both empty hold lists retain the complete ordinary docking result and inspectable data");
    no_pending_holds(report);
    for (const auto *code : {"pending_F11", "pending_F17"})
      require(std::count_if(report.at("issues").begin(), report.at("issues").end(),
                            [&](const Json &item) { return item.at("code") == code; }) == 0,
              "Both resolved inclusive endpoint findings must be absent");
    const Json invalid_hold = {{"x", 0}, {"y", 0}, {"w", 1}, {"h", 1},
                               {"firstDeck", 0}, {"lastDeck", 0}};
    for (const bool host_side : {true, false}) {
      auto invalid_host = host_request;
      auto invalid_visitor = visitor_request;
      auto &bad_blueprint = host_side ? invalid_host["blueprint"] : invalid_visitor["blueprint"];
      bad_blueprint["holds"] = Json::array({invalid_hold});
      const auto invalid = dock(invalid_host.dump(), 1, 14,
                                invalid_visitor.dump(), active, schema);
      const auto &fault = find_issue(invalid, "hold_span");
      require(invalid.at("pass") == false && invalid.at("data").is_null() &&
                  fault.at("severity") == "error" &&
                  fault.at("path") == (host_side ? "/host/blueprint/holds/0" : "/visitor/blueprint/holds/0") &&
                  fault.at("details").at("minimum") == 2,
              "Real invalid spans retain the exact host/visitor source paths under the settled minimum");
      no_pending_holds(invalid);
    }
  });

  suite.run("nested empty holds preserve ordinary carried-craft findings", [&] {
    auto carrier = blank();
    auto craft = blank();
    auto berth = module(1, "shuttleDock", 0, 0, 0);
    berth["craft"] = craft;
    carrier["decks"][0]["modules"].push_back(berth);
    carrier["nextId"] = 2;
    const auto baseline = validate(carrier.dump(), active, schema);
    const auto visitor_baseline = dock(host.dump(), 1, 14, carrier.dump(), active, schema);
    carrier["decks"][0]["modules"][0]["craft"]["holds"] = Json::array();
    const auto checked = validate(carrier.dump(), active, schema);
    require(checked.at("issues") == baseline.at("issues") && !checked.at("data").is_null(),
            "Nested empty holds preserve every ordinary structural finding");
    no_pending_holds(checked);
    const auto visitor_checked = dock(host.dump(), 1, 14, carrier.dump(), active, schema);
    require(visitor_checked.at("issues") == visitor_baseline.at("issues"),
            "Nested visitor no-op leaves docking findings unchanged");
    no_pending_holds(visitor_checked);
    carrier["buildType"] = "station";
    const auto host_checked = dock(carrier.dump(), 0, 1, wren.dump(), active, schema);
    require(host_checked.at("data").is_null() && has_issue(host_checked, "invalid_docking_target"),
            "A carried berth still is not a station docking target");
    no_pending_holds(host_checked);
  });

  suite.run(
      "blank ships and stations report ordinary structure; n/a stays in perf",
      [&] {
        for (const auto *build_type : {"ship", "station"}) {
          const auto bytes = blank(build_type).dump();
          const auto loaded = import_definition(bytes, active, schema);
          require(loaded.ok(),
                  "A blank design must import without formula rejection");
          const Json import_report = {{"issues", loaded.issues}};
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          performance_separated(import_report);
          no_excluded_values(loaded.value->definition.at("derived"));
          const auto report = validate(bytes, active, schema);
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          performance_separated(report);
          require(
              !report.at("data").is_null() &&
                  has_issue(report, "required_system"),
              "Blank validation must retain its inspectable structural report");
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          require(report.at("pass") == false &&
                      report.at("data").at("structuralPass") == false,
                  "Missing required systems still fail ordinary structure");
          for (const auto &item : report.at("issues"))
            require(item.at("severity") != "error" ||
                        item.at("code") == "required_system" ||
                        item.at("code") == "missing_airlock",
                    "A blank's only structural errors are missing required "
                    "systems and airlock: " +
                        item.dump());
          no_excluded_values(report.at("data").at("definition").at("derived"));
          // Performance-only separation: the same bytes report n/a in perf().
          const auto performance = perf(bytes, active, schema);
          require(!performance.at("data").is_null() &&
                      has_issue(performance, "stat_unavailable") &&
                      !has_issue(performance, "pending_F20"),
                  "perf() alone reports the blank's unavailable statistics");
        }
      });

  suite.run(
      "Wayfarer passes structure without performance diagnostics", [&] {
        const auto report = validate(host.dump(), active, schema);
        require(report.at("pass") == true &&
                    report.at("data").at("structuralPass") == true,
                "Engine-less Wayfarer must not fail for burn-rate formulas");
        // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
        performance_separated(report);
        for (const auto &item : report.at("issues"))
          require(item.at("severity") == "warning",
                  "Wayfarer structural report has no errors: " + item.dump());
        no_excluded_values(report.at("data").at("definition").at("derived"));
      });

  suite.run(
      "resolved port alignment preserves independent import advisories",
      [&] {
        // Permit an engine-less visitor so both otherwise valid participants
        // are engine-less, rather than only the station.
        auto data = dock_test::orthogonal_rules(active, schema).data();
        data["validation"]["requiredSystems"]["ship"] =
            Json::array({"bridge", "reactor", "lifeSupport"});
        const auto loaded = load_rules(data.dump(), schema);
        require(loaded.ok(), "Rules permitting an engine-less ship must load");
        const auto &configured = *loaded.value;
        const auto station = dock_test::orthogonal_station();
        auto visitor = dock_test::aligned_visitor();
        visitor["decks"][0]["modules"].erase(
            visitor["decks"][0]["modules"].end() - 1); // Remove the engine.

        for (int y : {10, 13}) {
          // The port is at (6,11). Both hatch placements face clear exterior
          // space, but only y=10 is within one cell of the port centre.
          visitor["decks"][0]["modules"][3]["y"] = y;
          const bool aligned = y == 10;
          const auto checked_host = validate(station.dump(), configured, schema);
          const auto checked_visitor = validate(visitor.dump(), configured, schema);
          Json expected = Json::array();
          for (const auto *participant : {&checked_host, &checked_visitor}) {
            require(participant->at("pass") == true,
                    "Unrelated formula exclusions cannot mask structural validity");
            // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
            performance_separated(*participant);
            no_excluded_values(
                participant->at("data").at("definition").at("derived"));
            // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
            for (const auto *code : {"pending_performance"}) {
              auto item = find_issue(*participant, code);
              require(item.at("severity") == "warning",
                      "Import advisories are nonblocking");
              item["path"] =
                  std::string(participant == &checked_host ? "/host" : "/visitor") +
                  item.at("path").get<std::string>();
              expected.push_back(std::move(item));
            }
          }

          for (bool matching : {true, false}) {
            DockOptions options;
            options.matchingAirlock = matching;
            const auto report = dock_test::dock_at_port(
                station, visitor, configured, schema, options);
            const bool pass = aligned || !matching;
            const auto &checks = report.at("data").at("checks");
            require(report.at("pass") == pass &&
                        report.at("status") == (pass ? "PASS" : "FAIL") &&
                        report.at("data").at("pending") == false &&
                        !has_issue(report, "pending_F21") &&
                        // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
                        !has_issue(report, "pending_F20") &&
                        !has_issue(report, "stat_unavailable"),
                    "Resolved port certification depends on matching, not F20");
            for (const auto *check : {"a", "b", "d"})
              require(checks.at(check).at("status") == "PASS",
                      "Other docking checks are independently satisfied");
            require(checks.at("c").at("status") ==
                            (!matching ? "DISABLED" : aligned ? "PASS" : "FAIL") &&
                        checks.at("c").at("details").at("alignedAirlockCount") ==
                            (aligned ? 1 : 0) &&
                        has_issue(report, "dock_no_matching_airlock") == !pass,
                    "Matching alone controls the resolved alignment failure");
            const auto &issues = report.at("issues");
            require(issues.size() == expected.size() + (pass ? 0U : 1U),
                    "Only the alignment failure may add to the import advisories");
            for (const auto &item : expected)
              require(std::count(issues.begin(), issues.end(), item) == 1,
                      "Both participants retain their own complete, prefixed "
                      "F20 and performance advisories");
          }
        }
      });

  suite.run("aligned port accepts an empty hold list and preserves import checks", [&] {
    const auto configured = dock_test::orthogonal_rules(active, schema);
    const auto station = dock_test::orthogonal_station();
    const auto visitor = dock_test::aligned_visitor();
    require(dock_test::dock_at_port(station, visitor, configured, schema)
                    .at("pass") == true,
            "The unmodified designs certify at an exactly one-cell offset");

    DockOptions disabled;
    disabled.structural = false;
    disabled.portReachability = false;
    disabled.matchingAirlock = false;
    disabled.approachClearance = false;
    for (const auto &options : {DockOptions{}, disabled}) {
      for (bool host_request : {true, false}) {
        auto host_input = station;
        auto visitor_input = visitor;
        (host_request ? host_input : visitor_input)["holds"] = Json::array();
        const auto report = dock_test::dock_at_port(host_input, visitor_input,
                                                    configured, schema, options);
        require(report.at("pass") == true && report.at("data").is_object() &&
                    !has_issue(report, "pending_F11") && !has_issue(report, "pending_F17"),
                "An empty hold list leaves the aligned port certifiable");
        (host_request ? host_input : visitor_input)["holds"].push_back(Json::object());
        const auto malformed = dock_test::dock_at_port(host_input, visitor_input,
                                                       configured, schema, options);
        require(malformed.at("pass") == false && malformed.at("data").is_null() &&
                    has_issue(malformed, "schema_error"),
                "A malformed hold remains an import rejection with all switches disabled");
      }

      // A schema-invalid coordinate takes precedence even when the same
      // incoming visitor specifies a hold list. Disabling (c) cannot
      // turn either import rejection into an alignment result.
      auto invalid = visitor;
      invalid["holds"] = Json::array();
      invalid["decks"][0]["modules"][3]["y"] = 10.5;
      const auto rejected = dock_test::dock_at_port(
          station, invalid, configured, schema, options);
      require(rejected.at("pass") == false &&
                  rejected.at("data").is_null() &&
                  dock_test::has_issue(rejected, "schema_error",
                                       "/visitor/decks/0/modules/3/y") &&
                  !has_issue(rejected, "pending_F11") &&
                  !has_issue(rejected, "pending_F17") &&
                  !has_issue(rejected, "pending_F21") &&
                  !has_issue(rejected, "dock_no_matching_airlock"),
              "Schema rejection must precede both hold and alignment evaluation");
    }
  });

  suite.run(
      "20 by 34 metre Wren has no port envelope and fails wrong-deck alignment", [&] {
        require(
            wren.at("derived").at("widthM") == 20 &&
                wren.at("derived").at("lengthM") == 34,
            "The owner-specified visitor must really measure 20 by 34 metres");
        port_alignment_rejected(dock(host.dump(), 1, 14, wren.dump(), active, schema));
      });

  suite.run(
      "visitor wider than the former port cap fails only wrong-deck alignment", [&] {
        auto wide = wren.at("blueprint");
        for (int x = 0; x < 26; ++x)
          wide["decks"][0]["floors"][std::to_string(x) + ",10"] = true;
        const auto checked = validate(wide.dump(), active, schema);
        require(checked.at("pass") == true && checked.at("data")
                                                      .at("definition")
                                                      .at("derived")
                                                      .at("widthM") == 52,
                "A connected 52-metre visitor must remain structurally valid");
        const auto old_rules =
            Json::parse(read("fixtures/v3/apsis-rules-v3.json"));
        bool beyond_old_cap = false;
        for (const auto &part : old_rules.at("parts"))
          if (part.at("id") == "dockingPort")
            beyond_old_cap =
                52 > part.at("docking").at("maxWidthM").get<double>();
        require(beyond_old_cap,
                "This visitor must exceed the actual historical port cap");
        port_alignment_rejected(dock(host.dump(), 1, 14, wide.dump(), active, schema));
      });

  suite.run(
      "multiple compatible exterior airlocks are counted without picking one",
      [&] {
        auto visitor = wren.at("blueprint");
        auto second = module(13, "airlock", 13, 3, 3);
        second["interface"] = "standard";
        visitor["decks"][0]["modules"].push_back(second);
        visitor["nextId"] = 14;
        const auto report =
            dock(host.dump(), 1, 14, visitor.dump(), active, schema);
        port_alignment_rejected(report);
        const Json counts = {{"airlockCount", 2},
                             {"compatibleInterfaceCount", 2},
                             {"exteriorOutwardCount", 2},
                             {"sameDeckExteriorCount", 0},
                             {"alignedAirlockCount", 0},
                             {"targetKind", "port"},
                             {"sameDeck", true},
                             {"singleAxis", true},
                             {"distanceMetric", "manhattan"},
                             {"referencePoint", "centres"},
                             {"maximumDistanceCells", 1}};
        require(report.at("data").at("checks").at("c").at("details") == counts,
                "The airlock check reports all candidates, with no chosen ID "
                "or guessed alignment");
        require(report.at("data").size() == 3,
                "Dock data contains target, checks and pending, without an "
                "airlock selection");
        auto &modules = visitor["decks"][0]["modules"];
        std::reverse(modules.begin(), modules.end());
        const auto reversed =
            dock(host.dump(), 1, 14, visitor.dump(), active, schema);
        require(reversed == report, "Reordering compatible candidates must not "
                                    "reveal a first-airlock picker");
      });

  suite.run(
      "rotation-only hangar fits with matching check disabled",
      [&] {
        const auto rotation_rules = rotation_only_hangar(active, schema);
        DockOptions options;
        options.matchingAirlock = false;
        const auto report =
            dock(host.dump(), 1, 15, wren.dump(), rotation_rules, schema, options);
        require(report.at("pass") == true &&
                    report.at("data").at("pending") == false,
                "Luna cardinal rotation certifies the swapped fit with c disabled");
        const auto &hangar = report.at("data").at("hangar");
        require(!has_issue(report, "pending_F19") &&
                    hangar.at("widthLengthFit") == true &&
                    hangar.at("visitorWidthM") == 20 &&
                    hangar.at("visitorLengthM") == 34 &&
                    hangar.at("deckCountFits") == true,
                "Luna four right-angle facings include the swapped envelope");
        for (const auto &part : rotation_rules.data().at("parts"))
          if (part.at("id") == "stationHangar") {
            for (const auto *key : {"maxWidthM", "maxLengthM", "maxDecks"})
              require(hangar.at(key) == part.at("docking").at(key),
                      "Hangar limits must come from active rules");
          }
        for (const auto &item : report.at("issues"))
          require(item.at("severity") != "error",
                  "No guessed hangar dimensional rejection");
      });

  suite.run(
      "hangar enforces deck cap independently of decided cardinal fit",
      [&] {
        const auto rotation_rules = rotation_only_hangar(active, schema);
        auto visitor = wren.at("blueprint");
        visitor["decks"][0]["modules"].push_back(
            module(13, "ladder", 13, 10, 0));
        for (std::uint64_t id : {14, 15})
          visitor["decks"].push_back(
              {{"name", "Linked deck"},
               {"floors", {{"13,10", true}}},
               {"modules", Json::array({module(id, "ladder", 13, 10, 0)})}});
        visitor["nextId"] = 16;
        require(validate(visitor.dump(), active, schema).at("pass") == true,
                "The over-cap visitor must have valid paired ladders and crew "
                "routes");
        const auto report =
            dock(host.dump(), 1, 15, visitor.dump(), rotation_rules, schema);
        const auto &issue = find_issue(report, "dock_hangar_deck_limit");
        const auto &data = report.at("data");
        const auto &hangar = data.at("hangar");
        require(
            report.at("pass") == false && issue.at("severity") == "error" &&
                issue.at("details").at("actual") == 3 &&
                issue.at("details").at("maximum") == hangar.at("maxDecks") &&
                hangar.at("deckCountFits") == false,
            "Three connected visitor decks exceed the active hangar deck cap");
        require(hangar.at("widthLengthFit") == true &&
                    !has_issue(report, "pending_F19"),
                "Enforcing the deck count preserves the decided cardinal fit");
        const auto &alignment = data.at("checks").at("c");
        require(alignment.at("enabled") == true &&
                    alignment.at("status") == "PENDING" &&
                    alignment.at("details").at("exteriorOutwardCount") == 1 &&
                    has_issue(report, "pending_F21"),
                "The eligible hangar airlock still awaits the F21 convention");
      });

  return suite.finish();
}
