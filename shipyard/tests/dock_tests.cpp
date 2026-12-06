#include "dock_test_support.hpp"

#include <array>
#include <string_view>
#include <tuple>

namespace {
using namespace dock_test;

struct Fault {
  char check;
  std::string_view code;
  std::string_view path;
  Json host;
  Json ship;
};

Fault fault(char check) {
  Fault result{check, "", "", orthogonal_station(), visitor()};
  switch (check) {
  case 'a':
    // The microreactor remains present but its one-cell footprint lacks floor.
    result.ship["decks"][0]["floors"].erase("5,3");
    result.code = "missing_floor";
    result.path = "/visitor/blueprint/decks/0/modules/1";
    break;
  case 'b':
    // Ring the nonwalkable port with nonwalkable seats. Every seat has crew
    // access from outside the ring; the port alone has none.
    for (const auto &[x, y] :
         std::array<std::pair<int, int>, 3>{{{5, 11}, {7, 11}, {6, 10}}})
      add_module(result.host, "shuttleSeats", x, y);
    result.code = "dock_port_unreachable";
    result.path = "/host/blueprint/decks/0/modules/4";
    break;
  case 'c':
    // Both labels are valid rule interfaces; the mismatch is docking legality,
    // not malformed input or an unusable visitor airlock.
    result.ship["decks"][0]["modules"][3]["interface"] = "cargo";
    result.code = "dock_no_matching_airlock";
    result.path = "/visitor/blueprint/decks";
    break;
  case 'd':
    // A connected U-shaped hull extension blocks the approach at y=14 while
    // leaving the port's immediately outward face (y=12) on the exterior.
    fill_rectangle(result.host, 10, 12, 1, 3);
    fill_rectangle(result.host, 6, 14, 4, 1);
    result.code = "dock_blocked_approach";
    result.path = "/host/blueprint/decks/0/modules/4";
    break;
  default:
    throw std::runtime_error("Unknown F18 check");
  }
  result.ship = aligned_visitor(std::move(result.ship));
  return result;
}

void disable(DockOptions &options, char check) {
  switch (check) {
  case 'a':
    options.structural = false;
    break;
  case 'b':
    options.portReachability = false;
    break;
  case 'c':
    options.matchingAirlock = false;
    break;
  case 'd':
    options.approachClearance = false;
    break;
  default:
    throw std::runtime_error("Unknown disabled F18 check");
  }
}

void caught(const Json &report, const Fault &input) {
  require(has_issue(report, input.code, input.path),
          std::string(input.code) + " must catch the enabled F18 fault");
  const auto key = std::string(1, input.check);
  const auto &check = report.at("data").at("checks").at(key);
  require(check.at("enabled") == true && check.at("status") == "FAIL",
          "The responsible F18 check must be enabled and FAIL");
  require(report.at("status") == "FAIL" && report.at("pass") == false,
          "Caught docking faults must fail the result envelope");
}

void paired_mutation(char check, const RulesSnapshot &active,
                     const SchemaSet &schema) {
  const auto input = fault(check);
  const auto enabled = dock_at_port(input.host, input.ship, active, schema);
  caught(enabled, input);

  DockOptions options;
  disable(options, check);
  const auto disabled =
      dock_at_port(input.host, input.ship, active, schema, options);
  require(!has_issue(disabled, input.code),
          "Disabling only the responsible option must miss this fault");
  const auto &checks = disabled.at("data").at("checks");
  for (const char letter : {'a', 'b', 'c', 'd'}) {
    const auto &entry = checks.at(std::string(1, letter));
    require(entry.at("enabled") == (letter != check),
            "Exactly one DockOptions check must be disabled");
    if (letter == check)
      require(entry.at("status") == "DISABLED",
              "The disabled check must report DISABLED");
    else
      require(entry.at("status") == "PASS",
              "Other checks must have no fault in the mutation fixture");
  }
  if (check == 'b' || check == 'd') {
    require(
        !has_issue(disabled,
                   check == 'b' ? "unreachable_component" : "blocked_approach",
                   input.path),
        "Selected-target duplicate findings under (a) must be suppressed");
    require(
        has_issue(enabled,
                  check == 'b' ? "unreachable_component" : "blocked_approach",
                  input.path),
        "Default (a) must retain the selected target's structural finding");
  }
  require(disabled.at("pass") == true &&
              disabled.at("data").at("pending") == false &&
              !has_issue(disabled, "pending_F21"),
          "Disabling the sole fault certifies the independently aligned control");
}

void structural_airlock_fault(bool blocked, const RulesSnapshot &active,
                              const SchemaSet &schema) {
  auto ship = visitor();
  // A second usable airlock isolates the faulty airlock's own finding from the
  // design-level requirement for at least one usable airlock.
  add_module(ship, "airlock", 11, 5, 3);
  if (blocked) {
    fill_rectangle(ship, 0, 8, 2, 1);
    fill_rectangle(ship, 0, 5, 1, 3);
  } else {
    // A left-edge airlock has no exterior-side floor; enclose its three inner
    // neighbors with reachable nonwalkable seats.
    for (const auto &[x, y] :
         std::array<std::pair<int, int>, 3>{{{2, 4}, {2, 6}, {3, 5}}})
      add_module(ship, "shuttleSeats", x, y);
  }
  ship = aligned_visitor(std::move(ship));
  const std::string_view code =
      blocked ? "blocked_approach" : "unreachable_component";
  const std::string_view path = "/visitor/blueprint/decks/0/modules/3";
  const auto station = orthogonal_station();
  const auto report = dock_at_port(station, ship, active, schema);
  require(has_issue(report, code, path),
          "Visitor airlock access and clearance must be structural findings");
  require(report.at("data").at("checks").at("a").at("status") == "FAIL" &&
              report.at("data").at("checks").at("c").at("status") == "PASS",
          "Visitor airlock faults belong to (a), with aligned candidates in (c)");
  for (const auto &item : report.at("issues"))
    if (item.at("code") == code && item.at("path") == path)
      require(
          item.at("severity") == "error" &&
              item.at("details").at("rule") ==
                  "/validation/checks/" + std::string(code),
          "Visitor access/clearance uses the active structural error severity");
  DockOptions options;
  options.structural = false;
  const auto disabled = dock_at_port(station, ship, active, schema, options);
  require(
      !has_issue(disabled, code) &&
          disabled.at("data").at("checks").at("c").at("status") == "PASS",
      "(c) must not duplicate visitor access/clearance when (a) is disabled");
  options = {};
  if (blocked)
    options.approachClearance = false;
  else
    options.portReachability = false;
  const auto target_disabled =
      dock_at_port(station, ship, active, schema, options);
  require(has_issue(target_disabled, code, path) &&
              target_disabled.at("data").at("checks").at("a").at("status") ==
                  "FAIL",
          "Disabling target access/clearance must retain visitor structural "
          "findings");

  auto changed_rules = active.data();
  changed_rules["validation"]["checks"][code]["severity"] = "warning";
  const auto warning_rules = load_rules(changed_rules.dump(), schema);
  require(warning_rules.ok(), "An active structural warning rule must load");
  const auto warning =
      dock_at_port(station, ship, *warning_rules.value, schema);
  require(warning.at("data").at("checks").at("a").at("status") == "PASS" &&
              warning.at("data").at("checks").at("c").at("status") == "PASS",
          "Rule-defined visitor warnings must not become errors or c failures");
  require(has_issue(warning, code, path),
          "Warning must preserve the precise finding");
  for (const auto &item : warning.at("issues"))
    if (item.at("code") == code && item.at("path") == path)
      require(item.at("severity") == "warning",
              "Active severity must be honored");
}

RulesSnapshot airlock_without_part_clearance(const RulesSnapshot &active,
                                             const SchemaSet &schema) {
  auto data = active.data();
  for (auto &part : data.at("parts"))
    if (part.at("id") == "airlock")
      part["clearApproach"] = false;
  auto loaded = load_rules(data.dump(), schema);
  require(loaded.ok(), "The rules can omit the part-level clearance check");
  return std::move(*loaded.value);
}

Json blocked_port_visitor() {
  auto ship = visitor();
  // A connected spur crosses the first airlock's y=5 approach at x=0.
  // The immediately outward cell (1,5) and the y=7 and y=8 approaches stay open.
  fill_rectangle(ship, 0, 3, 2, 1);
  fill_rectangle(ship, 0, 4, 1, 2);
  return ship;
}

void require_port_checks(const Json &report, bool pass, std::size_t aligned,
                         std::string_view structural_status) {
  const auto &data = report.at("data");
  const auto &checks = data.at("checks");
  require(report.at("pass") == pass &&
              report.at("status") == (pass ? "PASS" : "FAIL") &&
              data.at("pending") == false,
          "Port docking has a definite outcome");
  const auto &alignment = checks.at("c");
  require(checks.at("a").at("status") == structural_status &&
              checks.at("b").at("status") == "PASS" &&
              alignment.at("status") == "PASS" &&
              alignment.at("details").at("alignedAirlockCount") == aligned &&
              checks.at("d").at("status") == "PASS" &&
              !has_issue(report, "dock_no_matching_airlock"),
          "The structural outcome is independent of alignment and host checks");
}

void require_airlock_issue(const Json &report, std::string_view code,
                           std::string_view severity, std::size_t index,
                           std::uint64_t id) {
  const auto path =
      "/visitor/blueprint/decks/0/modules/" + std::to_string(index);
  const Json details = {{"deck", 0}, {"moduleId", id},
                        {"rule", "/validation/checks/" + std::string(code)}};
  const auto &check = report.at("data").at("checks").at("a");
  const auto &structural = check.at("details").at("structuralIssues");
  const auto matches = [&](const Json &item) {
    return item.at("code") == code && item.at("path") == path;
  };
  for (const Json *issues : {&report.at("issues"), &structural}) {
    const auto found = std::find_if(issues->begin(), issues->end(), matches);
    require(found != issues->end() &&
                std::count_if(issues->begin(), issues->end(), matches) == 1 &&
                found->at("severity") == severity &&
                found->at("details") == details,
            "Expected one structural finding for " + std::string(code) +
                " at " + path);
  }
}

void spare_airlock_alignment_boundary(const RulesSnapshot &active,
                                      const SchemaSet &schema) {
  const auto docking_rules = airlock_without_part_clearance(active, schema);
  const auto station = orthogonal_station();
  auto ship = blocked_port_visitor();
  add_module(ship, "airlock", 2, 8, 1); // Translates to (6,13), two cells away.
  ship = aligned_visitor(std::move(ship));
  const auto standalone = validate(ship.dump(), docking_rules, schema);
  require(standalone.at("pass") == true &&
              !has_issue(standalone, "blocked_approach"),
          "The clear spare airlock satisfies standalone structural validation");

  const auto blocked = dock_at_port(station, ship, docking_rules, schema);
  require_port_checks(blocked, false, 1, "FAIL");
  require_airlock_issue(blocked, "blocked_approach", "error", 3, 4);

  DockOptions options;
  options.structural = false;
  const auto disabled =
      dock_at_port(station, ship, docking_rules, schema, options);
  require_port_checks(disabled, true, 1, "DISABLED");
  require(!has_issue(disabled, "blocked_approach"),
          "Disabling structural validation suppresses the added finding");

  options = {};
  options.matchingAirlock = false;
  const auto matching_disabled =
      dock_at_port(station, ship, docking_rules, schema, options);
  const auto &disabled_checks = matching_disabled.at("data").at("checks");
  require(
      matching_disabled.at("pass") == true &&
          matching_disabled.at("data").at("pending") == false &&
          disabled_checks.at("a").at("status") == "PASS" &&
          disabled_checks.at("b").at("status") == "PASS" &&
          disabled_checks.at("c").at("enabled") == false &&
          disabled_checks.at("c").at("status") == "DISABLED" &&
          disabled_checks.at("d").at("status") == "PASS" &&
          !has_issue(matching_disabled, "blocked_approach"),
      "Disabling matching suppresses the alignment-specific clearance finding");
  const auto ordinary_structure =
      dock_at_port(station, ship, active, schema, options);
  require(ordinary_structure.at("pass") == false &&
              ordinary_structure.at("data").at("checks").at("a").at("status") ==
                  "FAIL",
          "Disabling matching preserves the ordinary visitor clearance check");
  require_airlock_issue(ordinary_structure, "blocked_approach", "error", 3, 4);

  ship["decks"][0]["modules"].back()["y"] = 12; // One cell from the port.
  const auto reachable_spare = dock_at_port(station, ship, docking_rules, schema);
  require_port_checks(reachable_spare, true, 2, "PASS");
  require(!has_issue(reachable_spare, "blocked_approach"),
          "The later aligned airlock supplies both crew access and clearance");

  auto data = docking_rules.data();
  data["validation"]["checks"]["blocked_approach"]["severity"] = "warning";
  const auto warning_rules = load_rules(data.dump(), schema);
  require(warning_rules.ok(), "The active clearance warning must load");
  const auto warning =
      dock_at_port(station, ship, *warning_rules.value, schema);
  require_port_checks(warning, true, 2, "PASS");
  require_airlock_issue(warning, "blocked_approach", "warning", 3, 4);

  // Changing only the spare's interface leaves standalone structure valid.
  ship["decks"][0]["modules"].back()["interface"] = "cargo";
  require(validate(ship.dump(), docking_rules, schema).at("pass") == true,
          "The cargo spare remains structurally usable");
  const auto wrong_interface = dock_at_port(station, ship, docking_rules, schema);
  require_port_checks(wrong_interface, false, 1, "FAIL");
  require_airlock_issue(wrong_interface, "blocked_approach", "error", 3, 4);

  auto cargo_station = station;
  cargo_station["decks"][0]["modules"].back()["interface"] = "cargo";
  const auto cargo_match = dock_at_port(cargo_station, ship, docking_rules, schema);
  require_port_checks(cargo_match, true, 1, "PASS");
  require(!has_issue(cargo_match, "blocked_approach"),
          "A cargo port can use the clear cargo airlock at the same position");
}

// Even warning-level supplemental diagnostics belong only to eligible port
// candidates. An independent ordinary warning must survive the same filters.
void supplemental_warning_candidate_scope(const RulesSnapshot &active,
                                          const SchemaSet &schema) {
  auto data = active.data();
  data["validation"]["checks"]["blocked_approach"]["severity"] = "warning";
  const auto ordinary = load_rules(data.dump(), schema);
  require(ordinary.ok(), "The ordinary clearance warning rules load");
  const auto relaxed = airlock_without_part_clearance(*ordinary.value, schema);
  const auto station = orthogonal_station();
  auto baseline = blocked_port_visitor();
  add_module(baseline, "airlock", 2, 7, 1);
  baseline = aligned_visitor(std::move(baseline));

  struct CandidateCase {
    const char *name;
    int y;
    const char *interface;
    bool inward;
    int compatible;
    int exterior;
    int aligned;
  };
  // The clear spare at (6,12) remains one cell from the port throughout.
  // The blocked candidate's spur crosses its approach at both y=9 and y=10.
  constexpr std::array<CandidateCase, 4> cases{{
      {"eligible", 10, "standard", false, 2, 2, 2},
      {"incompatible", 10, "cargo", false, 1, 1, 1},
      {"inward", 10, "standard", true, 2, 1, 1},
      {"beyond the bound", 9, "standard", false, 2, 2, 1},
  }};
  for (const auto &input : cases) {
    auto ship = baseline;
    auto &blocked = ship["decks"][0]["modules"][3];
    blocked["y"] = input.y;
    blocked["interface"] = input.interface;
    if (input.inward)
      fill_rectangle(ship, 5, 10, 1, 1);
    const std::string context = input.name;
    for (bool part_clearance : {false, true}) {
      const auto &rules = part_clearance ? *ordinary.value : relaxed;
      const auto standalone = validate(ship.dump(), rules, schema);
      require(standalone.at("pass") == true &&
                  has_issue(standalone, "blocked_approach") == part_clearance,
              context + ": only ordinary clearance applies to standalone input");

      for (bool matching : {false, true}) {
        DockOptions options;
        options.matchingAirlock = matching;
        const auto report = dock_at_port(station, ship, rules, schema, options);
        const auto &result = report.at("data");
        const auto &checks = result.at("checks");
        const auto &alignment = checks.at("c");
        const auto &counts = alignment.at("details");
        require(report.at("pass") == true && result.at("pending") == false &&
                    checks.at("a").at("status") == "PASS" &&
                    checks.at("b").at("status") == "PASS" &&
                    checks.at("d").at("status") == "PASS" &&
                    alignment.at("status") == (matching ? "PASS" : "DISABLED") &&
                    counts.at("airlockCount") == 2 &&
                    counts.at("compatibleInterfaceCount") == input.compatible &&
                    counts.at("exteriorOutwardCount") == input.exterior &&
                    counts.at("sameDeckExteriorCount") == input.exterior &&
                    counts.at("alignedAirlockCount") == input.aligned &&
                    !has_issue(report, "dock_no_matching_airlock") &&
                    !has_issue(report, "pending_F21"),
                context + ": the clear spare independently certifies the port");
        const bool expect_warning =
            part_clearance || (matching && input.aligned == 2);
        const auto &nested = checks.at("a").at("details").at("structuralIssues");
        for (const auto *issues : {&report.at("issues"), &nested}) {
          const auto count = std::count_if(
              issues->begin(), issues->end(), [](const Json &item) {
                return item.at("code") == "blocked_approach";
              });
          require(count == (expect_warning ? 1 : 0),
                  context + ": only eligible candidates get supplemental warnings");
        }
        if (expect_warning)
          require_airlock_issue(report, "blocked_approach", "warning", 3, 4);
      }
    }
  }
}

// A component can obstruct the outward approach even if its underlying hull
// floor is missing. Demoting invalid_blueprint lets us isolate that obstruction
// without relying on the usual floor-based clearance fixtures.
void component_only_port_obstruction(const RulesSnapshot &active,
                                     const SchemaSet &schema) {
  auto data = airlock_without_part_clearance(active, schema).data();
  data["validation"]["checks"]["invalid_blueprint"]["severity"] = "warning";
  const auto station = orthogonal_station();
  auto visitor = aligned_visitor();
  add_module(visitor, "airlock", 6, 13, 1); // Clear but two cells from the port.
  // Extend a connected walkable spur beside, not across, the outward lane
  // of either airlock. The seat can be serviced from (4,11) in both cases.
  fill_rectangle(visitor, 4, 11, 2, 1);
  const auto seat = add_module(visitor, "shuttleSeats", 4, 10);
  const auto seat_index = visitor.at("decks")[0].at("modules").size() - 1;
  const auto seat_path =
      "/visitor/blueprint/decks/0/modules/" + std::to_string(seat_index);
  const Json counts = {{"airlockCount", 2}, {"compatibleInterfaceCount", 2},
                       {"exteriorOutwardCount", 2}, {"sameDeckExteriorCount", 2},
                       {"alignedAirlockCount", 1}, {"targetKind", "port"},
                       {"sameDeck", true}, {"referencePoint", "centres"},
                       {"distanceMetric", "manhattan"}, {"singleAxis", true},
                       {"maximumDistanceCells", 1}};

  for (const auto *severity : {"error", "warning"}) {
    data["validation"]["checks"]["blocked_approach"]["severity"] = severity;
    const auto configured = load_rules(data.dump(), schema);
    require(configured.ok(), "Component-only obstruction rules must load");
    const auto &rules = *configured.value;
    for (bool blocked : {false, true}) {
      // Move only the unsupported seat across the service spur. No floor
      // tiles, airlock coordinates, or docking interfaces change.
      visitor["decks"][0]["modules"][seat_index]["y"] = blocked ? 10 : 12;
      const auto standalone = validate(visitor.dump(), rules, schema);
      require(standalone.at("pass") == true &&
                  has_issue(standalone, "missing_floor") &&
                  !has_issue(standalone, "unreachable_component") &&
                  !has_issue(standalone, "blocked_approach"),
              "A reachable unsupported seat is a standalone hull warning");

      for (bool matching : {false, true}) {
        DockOptions options;
        options.matchingAirlock = matching;
        const auto report =
            dock_at_port(station, visitor, rules, schema, options);
        const auto &result = report.at("data");
        const auto &checks = result.at("checks");
        const bool supplemental = blocked && matching;
        const bool pass = !supplemental || std::string_view(severity) == "warning";
        require(report.at("pass") == pass &&
                    report.at("status") == (pass ? "PASS" : "FAIL") &&
                    result.at("pending") == false &&
                    checks.at("a").at("status") == (pass ? "PASS" : "FAIL") &&
                    checks.at("b").at("status") == "PASS" &&
                    checks.at("c").at("status") == (matching ? "PASS" : "DISABLED") &&
                    checks.at("c").at("details") == counts &&
                    checks.at("d").at("status") == "PASS" &&
                    !has_issue(report, "dock_no_matching_airlock") &&
                    !has_issue(report, "pending_F21"),
                "Only the aligned visitor's approach is affected by the seat");
        require(has_issue(report, "blocked_approach") == supplemental,
                "Matching adds clearance only when a component blocks the lane");
        if (supplemental)
          require_airlock_issue(report, "blocked_approach", severity, 3, 4);

        // The underlying unsupported component remains an ordinary finding
        // regardless of the matching switch or supplemental severity.
        const Json missing_details = {{"deck", 0}, {"moduleId", seat},
                                      {"rule", "/validation/checks/invalid_blueprint"}};
        const auto &structural = checks.at("a").at("details").at("structuralIssues");
        for (const Json *issues : {&report.at("issues"), &structural}) {
          const auto is_seat_warning = [&](const Json &item) {
            return item.at("code") == "missing_floor" &&
                   item.at("path") == seat_path &&
                   item.at("severity") == "warning" &&
                   item.at("details") == missing_details;
          };
          require(std::count_if(issues->begin(), issues->end(), is_seat_warning) == 1,
                  "The unsupported seat warning remains unchanged");
        }
      }
    }
  }
}

// Both rows of a rotated hatch's outward face must remain clear for
// structural certification. A remote obstruction does not change its
// exterior classification or centre distance; an adjacent one does.
void rectangular_port_clearance(const RulesSnapshot &active,
                                const SchemaSet &schema) {
  auto data = active.data();
  for (auto &part : data["parts"]) {
    if (part.at("id") == "dockingPort")
      part["h"] = 2;
    if (part.at("id") == "airlock") {
      part["w"] = 2;
      part["clearApproach"] = false;
    }
  }
  const auto station = dock_test::station(); // 1x2 port at (6,10).
  auto visitor = aligned_visitor(); // Rotated 2x1 hatch at (6,10).
  add_module(visitor, "airlock", 6, 14, 1); // Usable, but four cells away.

  // The spurs are connected to the hull outside the hatch's two rows.
  // Both leave the adjacent outward column x=5 open at y=10 and y=11,
  // but intersect exactly one row of the hatch's approach at x=4.
  auto first_row = visitor;
  fill_rectangle(first_row, 4, 8, 2, 1);
  fill_rectangle(first_row, 4, 9, 1, 2);
  auto last_row = visitor;
  fill_rectangle(last_row, 4, 13, 2, 1);
  fill_rectangle(last_row, 4, 11, 1, 2);
  auto adjacent = last_row;
  fill_rectangle(adjacent, 5, 11, 1, 1);

  for (const auto *severity : {"error", "warning"}) {
    data["validation"]["checks"]["blocked_approach"]["severity"] = severity;
    const auto loaded = load_rules(data.dump(), schema);
    require(loaded.ok(), "The rectangular port and hatch rules load");
    const auto &rules = *loaded.value;
    require(validate(station.dump(), rules, schema).at("pass") == true,
            "The rectangular station port has a clear approach and crew "
            "access");

    struct Placement {
      const Json *ship;
      bool exterior;
      bool obstructed;
    };
    const std::array<Placement, 4> cases{{
        {&visitor, true, false},
        {&first_row, true, true},
        {&last_row, true, true},
        {&adjacent, false, true},
    }};
    for (const auto &[ship, exterior, obstructed] : cases) {
      const auto standalone = validate(ship->dump(), rules, schema);
      require(standalone.at("pass") == true &&
                  !has_issue(standalone, "blocked_approach"),
              "The clear, distant spare permits ordinary validation under "
              "relaxed hatch rules");
      for (const char disabled : {'-', 'a', 'c', 'd'}) {
        DockOptions options;
        if (disabled != '-')
          disable(options, disabled);
        const bool matching = disabled != 'c';
        const bool structural = disabled != 'a';
        const bool supplement =
            matching && structural && exterior && obstructed;
        const bool hard_clearance =
            supplement && std::string_view(severity) == "error";
        const bool mismatch = matching && !exterior;
        const bool pass = !hard_clearance && !mismatch;
        const auto report =
            dock_at_port(station, *ship, rules, schema, options);
        const auto &result = report.at("data");
        const auto &checks = result.at("checks");
        const auto &counts = checks.at("c").at("details");
        require(
            report.at("pass") == pass &&
                report.at("status") == (pass ? "PASS" : "FAIL") &&
                result.at("pending") == false && !result.contains("hangar") &&
                checks.at("a").at("status") ==
                    (!structural ? "DISABLED" : hard_clearance ? "FAIL" : "PASS") &&
                checks.at("b").at("status") == "PASS" &&
                checks.at("c").at("status") ==
                    (!matching ? "DISABLED" : exterior ? "PASS" : "FAIL") &&
                checks.at("d").at("status") ==
                    (disabled == 'd' ? "DISABLED" : "PASS") &&
                counts.at("airlockCount") == 2 &&
                counts.at("compatibleInterfaceCount") == 2 &&
                counts.at("exteriorOutwardCount") == (exterior ? 2 : 1) &&
                counts.at("sameDeckExteriorCount") == (exterior ? 2 : 1) &&
                counts.at("alignedAirlockCount") == (exterior ? 1 : 0) &&
                has_issue(report, "dock_no_matching_airlock") == mismatch &&
                !has_issue(report, "pending_F21"),
            "An adjacent floor excludes the hatch; a remote floor affects "
            "only structural clearance");
        const auto &nested =
            checks.at("a").at("details").at("structuralIssues");
        const auto clearance = [](const Json &item) {
          return item.at("code") == "blocked_approach";
        };
        for (const auto *issues : {&report.at("issues"), &nested})
          require(std::count_if(issues->begin(), issues->end(), clearance) ==
                      (supplement ? 1 : 0),
                  "Only an aligned obstructed hatch produces supplemental "
                  "clearance");
        if (supplement)
          require_airlock_issue(report, "blocked_approach", severity, 3, 4);
      }
    }
  }
}

void split_airlock_faults(const RulesSnapshot &active, const SchemaSet &schema) {
  const auto docking_rules = airlock_without_part_clearance(active, schema);
  auto ship = blocked_port_visitor();
  const auto clear_id = add_module(ship, "airlock", 2, 7, 1);
  // The clear airlock is one cell from the port but has three sealed inner
  // neighbors. The right-side spare has both qualities and is out of range.
  add_module(ship, "shuttleSeats", 2, 6);
  add_module(ship, "shuttleSeats", 2, 8);
  add_module(ship, "shuttleSeats", 3, 7);
  add_module(ship, "airlock", 11, 5, 3);
  ship = aligned_visitor(std::move(ship));

  const auto station = orthogonal_station();
  const auto split = dock_at_port(station, ship, docking_rules, schema);
  require_port_checks(split, false, 2, "FAIL");
  require_airlock_issue(split, "unreachable_component", "error", 5, clear_id);
  require_airlock_issue(split, "blocked_approach", "error", 3, 4);

  auto data = docking_rules.data();
  data["validation"]["checks"]["unreachable_component"]["severity"] = "warning";
  const auto warning_rules = load_rules(data.dump(), schema);
  require(warning_rules.ok(), "The active reachability warning must load");
  const auto warning = dock_at_port(station, ship, *warning_rules.value, schema);
  require_port_checks(warning, true, 2, "PASS");
  require_airlock_issue(warning, "unreachable_component", "warning", 5, clear_id);
  require(!has_issue(warning, "blocked_approach"),
          "The clear candidate satisfies every error-level structural rule");

  // Demoting clearance instead allows the reachable blocked candidate to
  // satisfy all error-level requirements, but cannot remove the ordinary
  // unreachable-component error of the other aligned airlock.
  data = docking_rules.data();
  data["validation"]["checks"]["blocked_approach"]["severity"] = "warning";
  const auto clearance_warning = load_rules(data.dump(), schema);
  require(clearance_warning.ok(), "The active clearance warning must load");
  const auto clearance_report =
      dock_at_port(station, ship, *clearance_warning.value, schema);
  require_port_checks(clearance_report, false, 2, "FAIL");
  require_airlock_issue(clearance_report, "blocked_approach", "warning", 3, 4);
  require_airlock_issue(clearance_report, "unreachable_component", "error", 5,
                        clear_id);

  // Both severities may be warnings; both distinct diagnostics remain, and
  // neither is a hard failure. Host-only switches cannot suppress them.
  data["validation"]["checks"]["unreachable_component"]["severity"] = "warning";
  const auto both_warnings = load_rules(data.dump(), schema);
  require(both_warnings.ok(), "Both structural warning rules must load");
  const auto both = dock_at_port(station, ship, *both_warnings.value, schema);
  require_port_checks(both, true, 2, "PASS");
  require_airlock_issue(both, "blocked_approach", "warning", 3, 4);
  require_airlock_issue(both, "unreachable_component", "warning", 5, clear_id);

  for (const char host_check : {'b', 'd'}) {
    DockOptions options;
    disable(options, host_check);
    const auto disabled =
        dock_at_port(station, ship, *both_warnings.value, schema, options);
    const auto &checks = disabled.at("data").at("checks");
    require(disabled.at("pass") == true &&
                disabled.at("data").at("pending") == false &&
                checks.at(std::string(1, host_check)).at("status") == "DISABLED" &&
                checks.at("a") == both.at("data").at("checks").at("a") &&
                checks.at("c") == both.at("data").at("checks").at("c"),
            "Host-only switches must preserve the visitor issues and alignment");
    require_airlock_issue(disabled, "blocked_approach", "warning", 3, 4);
    require_airlock_issue(disabled, "unreachable_component", "warning", 5,
                          clear_id);
  }
}

void ordinary_spare_airlock_fault(bool blocked, const RulesSnapshot &active,
                                 const SchemaSet &schema) {
  auto ship = blocked ? blocked_port_visitor() : visitor();
  if (!blocked) {
    add_module(ship, "shuttleSeats", 2, 4);
    add_module(ship, "shuttleSeats", 2, 6);
    add_module(ship, "shuttleSeats", 3, 5);
  }
  add_module(ship, "airlock", 2, 7, 1);
  ship = aligned_visitor(std::move(ship));

  const std::string_view code =
      blocked ? "blocked_approach" : "unreachable_component";
  constexpr std::string_view fault_path =
      "/visitor/blueprint/decks/0/modules/3";
  const auto station = orthogonal_station();
  const auto standalone = validate(ship.dump(), active, schema);
  require(standalone.at("pass") == false &&
              has_issue(standalone, code, "/blueprint/decks/0/modules/3") &&
              !has_issue(standalone, "missing_airlock"),
          "Ordinary validation reports the faulty airlock and accepts the spare");

  const auto docked = dock_at_port(station, ship, active, schema);
  require_port_checks(docked, false, 2, "FAIL");
  require_airlock_issue(docked, code, "error", 3, 4);
  const auto ordinary = std::find_if(
      standalone.at("issues").begin(), standalone.at("issues").end(),
      [&](const Json &item) {
        return item.at("code") == code &&
               item.at("path") == "/blueprint/decks/0/modules/3";
      });
  require(ordinary != standalone.at("issues").end(),
          "The standalone structural error is the regression oracle");
  auto expected = *ordinary;
  expected["path"] = fault_path;
  const auto &structural =
      docked.at("data").at("checks").at("a").at("details").at("structuralIssues");
  require(std::find(structural.begin(), structural.end(), expected) !=
              structural.end() &&
              std::find(docked.at("issues").begin(), docked.at("issues").end(),
                        expected) != docked.at("issues").end(),
          "An aligned spare cannot delete or replace an ordinary finding");

  // Reverse the relative order of the usable and faulty aligned candidates.
  // The fault follows the original module ID to its new array index.
  auto reordered = ship;
  auto &modules = reordered["decks"][0]["modules"];
  const auto new_index = modules.size() - 1;
  std::swap(modules[3], modules[new_index]);
  const auto reordered_report = dock_at_port(station, reordered, active, schema);
  require_port_checks(reordered_report, false, 2, "FAIL");
  require_airlock_issue(reordered_report, code, "error", new_index, 4);

  DockOptions options;
  options.matchingAirlock = false;
  const auto disabled = dock_at_port(station, ship, active, schema, options);
  const auto &checks = disabled.at("data").at("checks");
  require(disabled.at("pass") == false &&
              checks.at("a").at("status") == "FAIL" &&
              checks.at("c").at("status") == "DISABLED" &&
              checks.at("a") == docked.at("data").at("checks").at("a") &&
              disabled.at("issues") == docked.at("issues"),
          "Disabling matching must not change ordinary structural findings");
  require_airlock_issue(disabled, code, "error", 3, 4);

  options = {};
  options.structural = false;
  const auto no_structure = dock_at_port(station, ship, active, schema, options);
  require_port_checks(no_structure, true, 2, "DISABLED");
  require(!has_issue(no_structure, code),
          "Only disabling structural suppresses the ordinary visitor error");

  auto warning_data = active.data();
  warning_data["validation"]["checks"][code]["severity"] = "warning";
  const auto warning_rules = load_rules(warning_data.dump(), schema);
  require(warning_rules.ok(), "The ordinary airlock warning must load");
  const auto warning = dock_at_port(station, ship, *warning_rules.value, schema);
  require_port_checks(warning, true, 2, "PASS");
  require_airlock_issue(warning, code, "warning", 3, 4);

  // The faulty airlock stays within one cell; its interface excludes it from
  // matching. The usable standard spare still aligns and the cargo fault stays.
  auto wrong_interface = ship;
  wrong_interface["decks"][0]["modules"][3]["interface"] = "cargo";
  const auto unrelated = dock_at_port(station, wrong_interface, active, schema);
  require_port_checks(unrelated, false, 1, "FAIL");
  require_airlock_issue(unrelated, code, "error", 3, 4);
}

void port_airlock_without_command(const RulesSnapshot &active,
                                  const SchemaSet &schema) {
  auto data = active.data();
  data["validation"]["requiredSystems"]["ship"] =
      Json::array({"reactor", "lifeSupport", "engine"});
  data["validation"]["requiredAirlock"]["ship"] = false;
  const auto optional_command = load_rules(data.dump(), schema);
  require(optional_command.ok(), "Rules allowing an uncrewed visitor must load");

  auto ship = aligned_visitor();
  auto &modules = ship["decks"][0]["modules"];
  modules.erase(modules.begin()); // Remove the cockpit; the airlock keeps ID 4.
  const auto &docking_rules = *optional_command.value;
  const auto standalone = validate(ship.dump(), docking_rules, schema);
  require(standalone.at("pass") == true &&
              !has_issue(standalone, "unreachable_component"),
          "Ordinary validation permits this visitor without a command station");

  const auto report =
      dock_at_port(orthogonal_station(), ship, docking_rules, schema);
  require_port_checks(report, false, 1, "FAIL");
  require_airlock_issue(report, "unreachable_component", "error", 2, 4);

  DockOptions options;
  options.structural = false;
  const auto no_structure = dock_at_port(orthogonal_station(), ship,
                                         docking_rules, schema, options);
  require_port_checks(no_structure, true, 1, "DISABLED");
  require(!has_issue(no_structure, "unreachable_component"),
          "The supplemental access error belongs exclusively to structural");

  options = {};
  options.matchingAirlock = false;
  const auto no_matching = dock_at_port(orthogonal_station(), ship,
                                        docking_rules, schema, options);
  const auto &checks = no_matching.at("data").at("checks");
  require(no_matching.at("pass") == true &&
              checks.at("a").at("status") == "PASS" &&
              checks.at("c").at("status") == "DISABLED" &&
              !has_issue(no_matching, "unreachable_component"),
          "Disabling port matching removes only its supplemental access rule");

  data["validation"]["checks"]["unreachable_component"]["severity"] = "warning";
  const auto warning_rules = load_rules(data.dump(), schema);
  require(warning_rules.ok(), "The supplemental access warning rule loads");
  const auto warning = dock_at_port(orthogonal_station(), ship,
                                    *warning_rules.value, schema);
  require_port_checks(warning, true, 1, "PASS");
  require_airlock_issue(warning, "unreachable_component", "warning", 2, 4);
}
// Deduplication must distinguish both the module path and the fault code,
// even when standalone validation emits neither of the supplemental findings.
void overlapping_supplemental_faults(const RulesSnapshot &active,
                                     const SchemaSet &schema) {
  auto data = active.data();
  data["validation"]["requiredSystems"]["ship"] =
      Json::array({"reactor", "lifeSupport", "engine"});
  data["validation"]["requiredAirlock"]["ship"] = false;
  for (auto &part : data.at("parts")) {
    if (part.at("id") == "airlock")
      part["clearApproach"] = false;
    // Make a test-only hangar with the very same centre as the port and a
    // large enough envelope. Target kind is the only alignment distinction.
    if (part.at("id") == "stationHangar") {
      part["w"] = 1;
      part["h"] = 1;
      part["docking"]["maxWidthM"] = 30;
      part["docking"]["maxLengthM"] = 30;
    }
  }

  auto ship = blocked_port_visitor();
  const auto clear_id = add_module(ship, "airlock", 2, 7, 1);
  ship = aligned_visitor(std::move(ship));
  auto &modules = ship["decks"][0]["modules"];
  modules.erase(modules.begin()); // No command: neither hatch has crew access.
  const auto station = orthogonal_station();
  auto hangar_station = station;
  hangar_station["decks"][0]["modules"].back()["type"] = "stationHangar";

  for (bool legacy : {false, true}) {
    auto configured_data = data;
    if (legacy)
      configured_data["docking"].erase("alignment");
    const auto configured = load_rules(configured_data.dump(), schema);
    require(configured.ok(), "Relaxed rules and the test-only hangar must load");
    const auto &rules = *configured.value;
    const auto standalone = validate(ship.dump(), rules, schema);
    require(standalone.at("pass") == true &&
                !has_issue(standalone, "unreachable_component") &&
                !has_issue(standalone, "blocked_approach"),
            "Both visitor faults must be specific to aligned port candidates");
    require(validate(hangar_station.dump(), rules, schema).at("pass") == true,
            "The alternative hangar host has valid structure");

    const auto report = dock_at_port(station, ship, rules, schema);
    require_port_checks(report, false, 2, "FAIL");
    require_airlock_issue(report, "blocked_approach", "error", 2, 4);
    require_airlock_issue(report, "unreachable_component", "error", 2, 4);
    require_airlock_issue(report, "unreachable_component", "error", 4, clear_id);
    require(!has_issue(report, "blocked_approach",
                       "/visitor/blueprint/decks/0/modules/4"),
            "Only the first airlock has an obstructed approach");

    // Within (a) the two findings for one module must be sorted by code,
    // just as in the top-level issue list, not by the order of the checks.
    const Json expected_order = Json::array({
        Json::array({"/visitor/blueprint/decks/0/modules/2", "blocked_approach"}),
        Json::array({"/visitor/blueprint/decks/0/modules/2", "unreachable_component"}),
        Json::array({"/visitor/blueprint/decks/0/modules/4", "unreachable_component"})});
    const auto relevant_order = [](const Json &issues) {
      Json order = Json::array();
      for (const auto &item : issues)
        if (item.at("code") == "blocked_approach" ||
            item.at("code") == "unreachable_component")
          order.push_back(Json::array({item.at("path"), item.at("code")}));
      return order;
    };
    const auto &structural = report.at("data").at("checks").at("a")
                                 .at("details").at("structuralIssues");
    require(relevant_order(structural) == expected_order &&
                relevant_order(report.at("issues")) == expected_order,
            "Nested and public supplemental diagnostics have the same stable ordering");

    DockOptions options;
    options.matchingAirlock = false;
    const auto disabled = dock_at_port(station, ship, rules, schema, options);
    const auto &ordinary = disabled.at("data").at("checks").at("a");
    require(disabled.at("pass") == true && ordinary.at("status") == "PASS" &&
                !has_issue(disabled, "blocked_approach") &&
                !has_issue(disabled, "unreachable_component"),
            "Disabling matching eliminates all and only the supplemental faults");

    const auto hangar = dock_at_port(hangar_station, ship, rules, schema);
    const auto &hangar_data = hangar.at("data");
    const auto &hangar_checks = hangar_data.at("checks");
    const auto &matching = hangar_checks.at("c");
    require(hangar.at("pass") == false && hangar_data.at("pending") == true &&
                hangar_data.at("target").at("kind") == "hangar" &&
                hangar_data.at("hangar").at("widthLengthFit") == true &&
                hangar_data.at("hangar").at("deckCountFits") == true &&
                hangar_checks.at("a") == ordinary &&
                hangar_checks.at("b").at("status") == "PASS" &&
                hangar_checks.at("d").at("status") == "PASS" &&
                matching.at("status") == "PENDING" &&
                matching.at("details") == Json{{"airlockCount", 2},
                                               {"compatibleInterfaceCount", 2},
                                               {"exteriorOutwardCount", 2}} &&
                has_issue(hangar, "pending_F21") &&
                !has_issue(hangar, "pending_F19") &&
                !has_issue(hangar, "blocked_approach") &&
                !has_issue(hangar, "unreachable_component"),
            "A geometrically aligned hangar retains ordinary structure and pending F21");

    configured_data["validation"]["checks"]["unreachable_component"]["severity"] =
        "warning";
    const auto warning_rules = load_rules(configured_data.dump(), schema);
    require(warning_rules.ok(), "The supplemental access warning must load");
    const auto warning = dock_at_port(station, ship, *warning_rules.value, schema);
    require_port_checks(warning, true, 2, "PASS");
    require_airlock_issue(warning, "unreachable_component", "warning", 2, 4);
    require_airlock_issue(warning, "unreachable_component", "warning", 4,
                          clear_id);
    require(!has_issue(warning, "blocked_approach"),
            "The clear aligned candidate now satisfies every error-level rule");

    configured_data["validation"]["checks"]["blocked_approach"]["severity"] =
        "warning";
    const auto both_rules = load_rules(configured_data.dump(), schema);
    require(both_rules.ok(), "Both supplemental warning rules must load");
    const auto both = dock_at_port(station, ship, *both_rules.value, schema);
    require_port_checks(both, true, 2, "PASS");
    require_airlock_issue(both, "blocked_approach", "warning", 2, 4);
    require_airlock_issue(both, "unreachable_component", "warning", 2, 4);
    require_airlock_issue(both, "unreachable_component", "warning", 4, clear_id);
  }
}
// Host and visitor module identifiers are local to their respective
// blueprints. Matching and host clearance must not conflate their findings.
void host_visitor_clearance_collision(const RulesSnapshot &active,
                                      const SchemaSet &schema) {
  const auto rules = airlock_without_part_clearance(active, schema);
  const auto station = fault('d').host;
  auto ship = blocked_port_visitor();
  add_module(ship, "airlock", 2, 8, 1); // Clear but two cells from the port.
  ship = aligned_visitor(std::move(ship));
  auto &modules = ship["decks"][0]["modules"];
  std::swap(modules[3], modules[4]);
  // Give the blocked visitor airlock the same local ID and array index
  // as the host port, preserving the uniqueness of IDs within each input.
  std::swap(modules[3]["id"], modules[4]["id"]);

  const auto standalone = validate(ship.dump(), rules, schema);
  require(standalone.at("pass") == true &&
              !has_issue(standalone, "blocked_approach"),
          "Visitor clearance is only a supplemental fault for this port");

  constexpr std::string_view host_path = "/host/blueprint/decks/0/modules/4";
  constexpr std::string_view visitor_path =
      "/visitor/blueprint/decks/0/modules/4";
  const auto host_validation = validate(station.dump(), rules, schema);
  const auto &host_issues = host_validation.at("issues");
  const auto ordinary = std::find_if(
      host_issues.begin(), host_issues.end(), [](const Json &item) {
        return item.at("code") == "blocked_approach" &&
               item.at("path") == "/blueprint/decks/0/modules/4";
      });
  require(host_validation.at("pass") == false && ordinary != host_issues.end(),
          "The selected host port has an ordinary structural clearance fault");
  auto expected_host = *ordinary;
  expected_host["path"] = host_path;

  for (bool structural : {false, true}) {
    for (bool matching : {false, true}) {
      for (bool approach : {false, true}) {
        DockOptions options;
        options.structural = structural;
        options.matchingAirlock = matching;
        options.approachClearance = approach;
        const auto report = dock_at_port(station, ship, rules, schema, options);
        const auto &data = report.at("data");
        const auto &checks = data.at("checks");
        const auto &issues = report.at("issues");
        const auto &nested =
            checks.at("a").at("details").at("structuralIssues");
        const bool visitor_fault = structural && matching;
        const bool host_fault = structural && approach;
        const bool pass = !approach && !visitor_fault;
        require(
            report.at("pass") == pass &&
                report.at("status") == (pass ? "PASS" : "FAIL") &&
                data.at("pending") == false &&
                checks.at("a").at("status") ==
                    (!structural ? "DISABLED"
                                 : (matching || approach ? "FAIL" : "PASS")) &&
                checks.at("b").at("status") == "PASS" &&
                checks.at("c").at("status") ==
                    (matching ? "PASS" : "DISABLED") &&
                checks.at("c").at("details").at("alignedAirlockCount") == 1 &&
                checks.at("d").at("status") ==
                    (approach ? "FAIL" : "DISABLED") &&
                !has_issue(report, "dock_no_matching_airlock") &&
                !has_issue(report, "pending_F21"),
            "Each switch changes only its own clearance requirement");

        require(std::count(issues.begin(), issues.end(), expected_host) ==
                        (host_fault ? 1 : 0) &&
                    std::count(nested.begin(), nested.end(), expected_host) ==
                        (approach ? 1 : 0) &&
                    has_issue(report, "dock_blocked_approach", host_path) ==
                        approach,
                "Host clearance diagnostics retain their ordinary attribution");
        if (visitor_fault) {
          require_airlock_issue(report, "blocked_approach", "error", 4, 5);
        } else {
          require(
              !has_issue(report, "blocked_approach", visitor_path) &&
                  std::none_of(nested.begin(), nested.end(),
                               [&](const Json &item) {
                                 return item.at("code") == "blocked_approach" &&
                                        item.at("path") == visitor_path;
                               }),
              "Disabled structural or matching check adds no visitor fault");
        }
        require(
            !has_issue(report, "dock_blocked_approach", visitor_path),
            "The dedicated host approach diagnostic cannot target the visitor");
      }
    }
  }
}

void clearance_alignment_transition(const RulesSnapshot &active,
                                    const SchemaSet &schema) {
  // Only the selected port moves: (6,11) is one axial cell from
  // the blocked visitor at (6,10), while (7,11) is diagonal.
  // The clear visitor at (6,13) remains out of range in both cases.
  auto ship = blocked_port_visitor();
  add_module(ship, "airlock", 2, 8, 1);
  ship = aligned_visitor(std::move(ship));
  constexpr std::string_view path = "/visitor/blueprint/decks/0/modules/3";
  for (bool ordinary : {false, true}) {
    auto data = active.data();
    for (auto &part : data["parts"])
      if (part.at("id") == "airlock")
        part["clearApproach"] = ordinary;
    data["validation"]["checks"]["docking"]["severity"] = "warning";
    const auto loaded = load_rules(data.dump(), schema);
    require(loaded.ok(), "Both clearance policies must load");
    const auto &configured = *loaded.value;
    const auto standalone = validate(ship.dump(), configured, schema);
    require(standalone.at("pass") == !ordinary &&
                has_issue(standalone, "blocked_approach",
                          "/blueprint/decks/0/modules/3") == ordinary,
            "The visitor's ordinary clearance fault depends only on "
            "the part rule");

    for (bool aligned : {false, true}) {
      auto host = orthogonal_station();
      if (!aligned)
        host["decks"][0]["modules"].back()["x"] = 7;
      require(validate(host.dump(), configured, schema).at("pass") == true,
              "Both target positions keep the host valid");

      for (bool structural : {false, true}) {
        for (bool matching : {false, true}) {
          DockOptions options;
          options.structural = structural;
          options.matchingAirlock = matching;
          const auto report =
              dock_at_port(host, ship, configured, schema, options);
          const auto &result = report.at("data");
          const auto &checks = result.at("checks");
          const auto &counts = checks.at("c").at("details");
          const bool supplemental = structural && matching && aligned;
          const bool clearance = structural && (ordinary || supplemental);
          const bool mismatch = matching && !aligned;
          const bool pass = !clearance && !mismatch;
          require(report.at("pass") == pass &&
                      report.at("status") == (pass ? "PASS" : "FAIL") &&
                      result.at("pending") == false &&
                      checks.at("a").at("enabled") == structural &&
                      checks.at("c").at("enabled") == matching &&
                      checks.at("a").at("status") == (!structural ? "DISABLED"
                                                      : clearance ? "FAIL"
                                                                  : "PASS") &&
                      checks.at("b").at("status") == "PASS" &&
                      checks.at("d").at("status") == "PASS" &&
                      checks.at("c").at("status") == (!matching ? "DISABLED"
                                                      : aligned ? "PASS"
                                                                : "FAIL") &&
                      counts.at("airlockCount") == 2 &&
                      counts.at("compatibleInterfaceCount") == 2 &&
                      counts.at("exteriorOutwardCount") == 2 &&
                      counts.at("sameDeckExteriorCount") == 2 &&
                      counts.at("alignedAirlockCount") == (aligned ? 1 : 0) &&
                      !has_issue(report, "pending_F21"),
                  "Alignment and ordinary clearance have independent "
                  "outcomes even when both fail");

          const auto &issues = report.at("issues");
          const auto is_matching = [](const Json &item) {
            return item.at("code") == "dock_no_matching_airlock";
          };
          require(std::count_if(issues.begin(), issues.end(), is_matching) ==
                      (mismatch ? 1 : 0),
                  "Only enabled failed alignment emits its diagnostic");
          if (mismatch) {
            const auto found =
                std::find_if(issues.begin(), issues.end(), is_matching);
            require(found->at("severity") == "warning" &&
                        found->at("path") == "/visitor/blueprint/decks",
                    "Warning-severity alignment failure remains blocking");
          }
          const auto &nested =
              checks.at("a").at("details").at("structuralIssues");
          const auto is_clearance = [&](const Json &item) {
            return item.at("code") == "blocked_approach" &&
                   item.at("path") == path;
          };
          require(std::count_if(nested.begin(), nested.end(), is_clearance) ==
                          (ordinary || supplemental ? 1 : 0) &&
                      std::count_if(issues.begin(), issues.end(),
                                    is_clearance) == (clearance ? 1 : 0),
                  "Ordinary faults persist in measurements; supplemental "
                  "faults require both checks and an aligned candidate");
          if (clearance)
            require_airlock_issue(report, "blocked_approach", "error", 3, 4);
        }
      }
    }
  }
}
// Combine the independent host faults with a visitor whose access fault is
// specific to port alignment. Every combination of public switches must
// preserve both the measurements and the appropriate scope of diagnostics.
void simultaneous_port_faults(const RulesSnapshot &active,
                              const SchemaSet &schema) {
  auto data = active.data();
  data["validation"]["requiredSystems"]["ship"] =
      Json::array({"reactor", "lifeSupport", "engine"});
  data["validation"]["requiredAirlock"]["ship"] = false;
  data["validation"]["checks"]["docking"]["severity"] = "warning";
  const auto loaded = load_rules(data.dump(), schema);
  require(loaded.ok(),
          "Rules for the uncrewed visitor and warning docking load");
  const auto &configured = *loaded.value;

  // The reachability ring and the approach spur from the independent F18
  // fixtures affect the same host port without changing its centre.
  auto station = fault('b').host;
  fill_rectangle(station, 10, 12, 1, 3);
  fill_rectangle(station, 6, 14, 4, 1);
  constexpr std::string_view host_path = "/host/blueprint/decks/0/modules/4";
  constexpr std::string_view visitor_path =
      "/visitor/blueprint/decks/0/modules/2";
  const auto host_validation = validate(station.dump(), configured, schema);
  require(has_issue(host_validation, "unreachable_component",
                    "/blueprint/decks/0/modules/4") &&
              has_issue(host_validation, "blocked_approach",
                        "/blueprint/decks/0/modules/4"),
          "The selected port independently has both ordinary host faults");

  auto ship = aligned_visitor();
  auto &modules = ship["decks"][0]["modules"];
  modules.erase(modules.begin()); // No command station; airlock keeps ID 4.
  for (bool aligned : {false, true}) {
    // Host (6,11), airlock (6,10) or (6,9). Both visitor positions have
    // exterior, unobstructed approaches but no crew route.
    modules[2]["y"] = aligned ? 10 : 9;
    const auto standalone = validate(ship.dump(), configured, schema);
    require(standalone.at("pass") == true &&
                !has_issue(standalone, "unreachable_component") &&
                !has_issue(standalone, "blocked_approach"),
            "The access fault is supplemental only if the visitor aligns");

    for (unsigned mask = 0; mask < 16; ++mask) {
      DockOptions options;
      options.structural = (mask & 1U) != 0;
      options.portReachability = (mask & 2U) != 0;
      options.matchingAirlock = (mask & 4U) != 0;
      options.approachClearance = (mask & 8U) != 0;
      const auto report =
          dock_at_port(station, ship, configured, schema, options);
      const auto &result = report.at("data");
      const auto &checks = result.at("checks");
      const auto &nested = checks.at("a").at("details").at("structuralIssues");
      const bool supplement =
          options.structural && options.matchingAirlock && aligned;
      const bool mismatch = options.matchingAirlock && !aligned;
      const bool structural_failure =
          options.structural &&
          (options.portReachability || options.approachClearance || supplement);
      const bool pass = !structural_failure && !options.portReachability &&
                        !options.approachClearance && !mismatch;
      const auto context = " (enabled mask " + std::to_string(mask) +
                           (aligned ? ", aligned)" : ", outside limit)");
      require(report.at("pass") == pass &&
                  report.at("status") == (pass ? "PASS" : "FAIL") &&
                  result.at("pending") == false &&
                  !has_issue(report, "pending_F21"),
              "All enabled definite failures remain blocking" + context);

      const auto expect_check = [&](const char *letter, bool enabled,
                                    bool fails) {
        const auto &check = checks.at(letter);
        require(check.at("enabled") == enabled &&
                    check.at("status") == (!enabled ? "DISABLED"
                                           : fails  ? "FAIL"
                                                    : "PASS"),
                std::string("Independent status of check ") + letter + context);
      };
      expect_check("a", options.structural, structural_failure);
      expect_check("b", options.portReachability, true);
      expect_check("c", options.matchingAirlock, !aligned);
      expect_check("d", options.approachClearance, true);
      require(checks.at("b").at("details").at("crewReachable") == false &&
                  checks.at("d").at("details").at("approachClear") == false &&
                  checks.at("c").at("details") ==
                      Json{{"airlockCount", 1},
                           {"compatibleInterfaceCount", 1},
                           {"exteriorOutwardCount", 1},
                           {"sameDeckExteriorCount", 1},
                           {"alignedAirlockCount", aligned ? 1 : 0},
                           {"targetKind", "port"},
                           {"sameDeck", true},
                           {"referencePoint", "centres"},
                           {"distanceMetric", "manhattan"},
                           {"singleAxis", true},
                           {"maximumDistanceCells", 1}},
              "Switches do not alter any measured docking facts" + context);

      const auto count_issue = [](const Json &issues, std::string_view code,
                                  std::string_view path) {
        return std::count_if(
            issues.begin(), issues.end(), [&](const Json &item) {
              return item.at("code") == code && item.at("path") == path;
            });
      };
      const auto &issues = report.at("issues");
      for (const auto &[code, dedicated, enabled] :
           std::array<std::tuple<const char *, const char *, bool>, 2>{
               {{"unreachable_component", "dock_port_unreachable",
                 options.portReachability},
                {"blocked_approach", "dock_blocked_approach",
                 options.approachClearance}}}) {
        require(count_issue(nested, code, host_path) == (enabled ? 1 : 0) &&
                    count_issue(issues, code, host_path) ==
                        (options.structural && enabled ? 1 : 0) &&
                    count_issue(issues, dedicated, host_path) ==
                        (enabled ? 1 : 0),
                "Host checks suppress only their own selected-target findings" +
                    context);
      }
      require(count_issue(issues, "dock_no_matching_airlock",
                          "/visitor/blueprint/decks") == (mismatch ? 1 : 0) &&
                  count_issue(nested, "unreachable_component", visitor_path) ==
                      (supplement ? 1 : 0) &&
                  count_issue(issues, "unreachable_component", visitor_path) ==
                      (supplement ? 1 : 0),
              "Alignment failure and supplemental visitor access have distinct "
              "scope" +
                  context);
      if (supplement)
        require_airlock_issue(report, "unreachable_component", "error", 2, 4);
      for (const auto &item : issues)
        if (item.at("code") == "dock_port_unreachable" ||
            item.at("code") == "dock_blocked_approach" ||
            item.at("code") == "dock_no_matching_airlock")
          require(item.at("severity") == "warning",
                  "Dedicated docking failures use the configured severity" +
                      context);
    }
  }
}

void wide_module_identity(const RulesSnapshot &active,
                          const SchemaSet &schema) {
  // The two legal IDs share all low 32 bits. Their magnitude must not affect
  // target selection, candidate eligibility or the structural issue identity.
  constexpr std::uint64_t high_id = (1ULL << 53) - 2;
  constexpr std::uint64_t low_id = (1ULL << 32) - 2;
  auto data = active.data();
  data["limits"]["maxModuleId"] = high_id;
  for (auto &part : data["parts"])
    if (part.at("id") == "airlock")
      part["clearApproach"] = false;
  const auto loaded = load_rules(data.dump(), schema);
  require(loaded.ok(), "The largest permitted module ID limit loads");
  const auto &rules = *loaded.value;

  auto station = orthogonal_station();
  add_module(station, "dockingPort", 8, 11);
  station["decks"][0]["modules"][4]["id"] = high_id;
  station["decks"][0]["modules"][5]["id"] = low_id;
  station["nextId"] = high_id + 1;

  auto ship = blocked_port_visitor();
  add_module(ship, "airlock", 2, 8, 1);
  ship = aligned_visitor(std::move(ship));
  auto &modules = ship["decks"][0]["modules"];
  modules[3]["id"] = high_id;
  modules[5]["id"] = low_id;
  ship["nextId"] = high_id + 1;

  require(
      validate(station.dump(), rules, schema).at("pass") == true &&
          validate(ship.dump(), rules, schema).at("pass") == true,
      "Distinct full-width IDs and the maximum nextId preserve valid designs");

  for (bool reversed : {false, true}) {
    if (reversed)
      std::reverse(station["decks"][0]["modules"].begin(),
                   station["decks"][0]["modules"].end());

    // The high-ID port at (6,11) matches the blocked airlock at (6,10).
    // The low-ID port at (8,11) matches neither of the visitor's airlocks.
    const auto blocked =
        dock(station.dump(), 0, high_id, ship.dump(), rules, schema);
    require_port_checks(blocked, false, 1, "FAIL");
    require(blocked.at("data").at("target").at("moduleId") == high_id,
            "The full-width selected target ID survives docking");
    require_airlock_issue(blocked, "blocked_approach", "error", 3, high_id);

    const auto distant =
        dock(station.dump(), 0, low_id, ship.dump(), rules, schema);
    const auto &result = distant.at("data");
    const auto &checks = result.at("checks");
    require(result.at("target").at("moduleId") == low_id &&
                distant.at("pass") == false && result.at("pending") == false &&
                checks.at("a").at("status") == "PASS" &&
                checks.at("b").at("status") == "PASS" &&
                checks.at("d").at("status") == "PASS" &&
                checks.at("c").at("status") == "FAIL" &&
                checks.at("c").at("details").at("alignedAirlockCount") == 0 &&
                has_issue(distant, "dock_no_matching_airlock") &&
                !has_issue(distant, "blocked_approach") &&
                !has_issue(distant, "pending_F21"),
            "The port with colliding low bits has its own centre and outcome");
  }

  // Sliding only the distinct low-ID spare into alignment supplies a usable
  // candidate without changing the high-ID blocked airlock's geometry.
  modules[5]["y"] = 12;
  const auto spare =
      dock(station.dump(), 0, high_id, ship.dump(), rules, schema);
  require_port_checks(spare, true, 2, "PASS");
  require(!has_issue(spare, "blocked_approach"),
          "A usable aligned spare is distinct from the blocked high-ID hatch");

  data["validation"]["checks"]["blocked_approach"]["severity"] = "warning";
  const auto warning_rules = load_rules(data.dump(), schema);
  require(warning_rules.ok(), "The clearance warning rules load");
  const auto warning = dock(station.dump(), 0, high_id, ship.dump(),
                            *warning_rules.value, schema);
  require_port_checks(warning, true, 2, "PASS");
  require_airlock_issue(warning, "blocked_approach", "warning", 3, high_id);
}

} // namespace

int main(int argc, char **argv) {
  using namespace dock_test;
  const auto schema = schemas();
  const auto active = orthogonal_rules(rules(schema), schema);
  Suite suite;

  if (argc > 1) {
    if ((argc != 3 && argc != 5) ||
        std::string_view(argv[1]) != "--enabled-only" ||
        std::string_view(argv[2]).size() != 1 ||
        (argc == 5 && (std::string_view(argv[3]) != "--disable" ||
                       std::string_view(argv[4]).size() != 1))) {
      std::cerr << "Usage: shipyard-dock-tests --enabled-only a|b|c|d "
                   "[--disable a|b|c|d]\n";
      return 2;
    }
    suite.run("enabled-only F18 assertion", [&] {
      const auto input = fault(argv[2][0]);
      DockOptions options;
      if (argc == 5)
        disable(options, argv[4][0]);
      caught(dock_at_port(input.host, input.ship, active, schema, options),
             input);
    });
    return suite.finish();
  }

  suite.run("baseline station and visitor are structurally valid", [&] {
    const auto station = orthogonal_station();
    require(validate(station.dump(), active, schema).at("pass") == true,
            "Independent host fixture must pass structural validation");
    require(validate(visitor().dump(), active, schema).at("pass") == true,
            "Independent visitor fixture must pass structural validation");
    const auto report = dock_at_port(station, aligned_visitor(), active, schema);
    require(
        report.at("data").at("checks").at("a").at("status") == "PASS" &&
            report.at("data").at("checks").at("b").at("status") == "PASS" &&
            report.at("data").at("checks").at("d").at("status") == "PASS" &&
            report.at("data").at("checks").at("c").at("status") == "PASS" &&
            report.at("pass") == true && !has_issue(report, "pending_F21"),
        "The same-deck orthogonal control certifies all four docking checks");
  });
  for (const char check : {'a', 'b', 'c', 'd'})
    suite.run("F18(" + std::string(1, check) + ") independent disable mutation",
              [&] { paired_mutation(check, active, schema); });

  suite.run("port alignment preserves the ordinary required-airlock rule", [&] {
    // With only a blocked exterior hatch, standalone validation must still
    // diagnose the missing *usable* airlock. The part-level exemption removes
    // the ordinary blocked_approach finding, not requiredAirlock. The aligned
    // hatch then contributes its own clearance warning only during docking.
    const auto station = orthogonal_station();
    const auto ship = aligned_visitor(blocked_port_visitor());
    auto data = airlock_without_part_clearance(active, schema).data();
    data["validation"]["checks"]["blocked_approach"]["severity"] = "warning";
    constexpr std::string_view missing_path = "/visitor/blueprint/decks";
    for (bool required : {true, false}) {
      data["validation"]["requiredAirlock"]["ship"] = required;
      for (const auto *severity : {"error", "warning"}) {
        data["validation"]["checks"]["missing_airlock"]["severity"] = severity;
        const auto configured = load_rules(data.dump(), schema);
        require(configured.ok(), "Required-airlock rule variations must load");
        const auto &rules = *configured.value;
        require(validate(station.dump(), rules, schema).at("pass") == true,
                "Host structure is unaffected by the visitor rule");
        const auto standalone = validate(ship.dump(), rules, schema);
        const bool ordinary_error =
            required && std::string_view(severity) == "error";
        require(standalone.at("pass") == !ordinary_error &&
                    !has_issue(standalone, "blocked_approach") &&
                    has_issue(standalone, "missing_airlock",
                              "/blueprint/decks") == required,
                "Ordinary validation distinguishes required usable airlocks "
                "from the part-level clearance check");

        const auto missing = [](const Json &item) {
          return item.at("code") == "missing_airlock";
        };
        Json ordinary_issue;
        if (required) {
          const auto &issues = standalone.at("issues");
          const auto found =
              std::find_if(issues.begin(), issues.end(), missing);
          require(found != issues.end() &&
                      std::count_if(issues.begin(), issues.end(), missing) ==
                          1 &&
                      found->at("severity") == severity &&
                      found->at("details").at("rule") ==
                          "/validation/checks/missing_airlock",
                  "The standalone finding retains its own configured severity");
          ordinary_issue = *found;
          ordinary_issue["path"] = missing_path;
        }

        for (bool structural : {false, true}) {
          for (bool matching : {false, true}) {
            DockOptions options;
            options.structural = structural;
            options.matchingAirlock = matching;
            const auto report =
                dock_at_port(station, ship, rules, schema, options);
            const auto &result = report.at("data");
            const auto &checks = result.at("checks");
            const auto &nested =
                checks.at("a").at("details").at("structuralIssues");
            const bool pass = !structural || !ordinary_error;
            const bool supplement = structural && matching;
            require(report.at("pass") == pass &&
                        report.at("status") == (pass ? "PASS" : "FAIL") &&
                        result.at("pending") == false &&
                        checks.at("a").at("status") == (!structural ? "DISABLED"
                                                        : pass      ? "PASS"
                                                                    : "FAIL") &&
                        checks.at("b").at("status") == "PASS" &&
                        checks.at("c").at("status") ==
                            (matching ? "PASS" : "DISABLED") &&
                        checks.at("c").at("details").at(
                            "alignedAirlockCount") == 1 &&
                        checks.at("d").at("status") == "PASS" &&
                        !has_issue(report, "dock_no_matching_airlock") &&
                        !has_issue(report, "pending_F21"),
                    "A resolved geometric match cannot override ordinary "
                    "airlock legality");

            const auto require_missing = [&](const Json &issues,
                                             bool expected) {
              require(std::count_if(issues.begin(), issues.end(), missing) ==
                          (expected ? 1 : 0),
                      "The ordinary required-airlock finding is neither lost "
                      "nor duplicated");
              if (expected)
                require(*std::find_if(issues.begin(), issues.end(), missing) ==
                            ordinary_issue,
                        "Docking keeps the exact standalone issue with the "
                        "visitor prefix");
            };
            require_missing(nested, required);
            require_missing(report.at("issues"), required && structural);
            const auto blocked = [](const Json &item) {
              return item.at("code") == "blocked_approach";
            };
            for (const auto *issues : {&nested, &report.at("issues")})
              require(std::count_if(issues->begin(), issues->end(), blocked) ==
                          (supplement ? 1 : 0),
                      "Only enabled aligned structural checking adds the "
                      "clearance warning");
            if (supplement)
              require_airlock_issue(report, "blocked_approach", "warning", 3,
                                    4);
          }
        }
      }
    }
  });
  suite.run("relaxed host structure cannot certify an unusable selected port", [&] {
    // A station may be structurally legal without a bridge or with a port
    // exempt from the ordinary part-level clearance rule. Neither exemption
    // disables the dedicated F18(b)/(d) checks for the selected port.
    auto data = active.data();
    data["validation"]["requiredSystems"]["station"] =
        Json::array({"reactor", "lifeSupport"});
    data["validation"]["requiredAirlock"]["station"] = false;
    data["validation"]["checks"]["docking"]["severity"] = "warning";
    for (auto &part : data["parts"])
      if (part.at("id") == "dockingPort")
        part["clearApproach"] = false;
    const auto loaded = load_rules(data.dump(), schema);
    require(loaded.ok(), "Relaxed ordinary station rules must load");
    const auto &configured = *loaded.value;

    for (bool has_bridge : {false, true}) {
      for (bool blocked : {false, true}) {
        auto host = blocked ? fault('d').host : orthogonal_station();
        if (!has_bridge)
          host["decks"][0]["modules"].erase(
              host["decks"][0]["modules"].begin());
        // The selected port keeps ID 5 even when removing the bridge
        // changes its array index.
        const auto path = std::string("/host/blueprint/decks/0/modules/") +
                          (has_bridge ? "4" : "3");
        const auto standalone = validate(host.dump(), configured, schema);
        require(standalone.at("pass") == true &&
                    !has_issue(standalone, "unreachable_component") &&
                    !has_issue(standalone, "blocked_approach"),
                "Ordinary validation does not report either host fault");

        for (bool aligned : {true, false}) {
          auto ship = aligned_visitor();
          // Distance from the selected 1x1 port at (6,11) is exactly one
          // or two cells. The visitor itself has clear, reachable airlock.
          ship["decks"][0]["modules"][3]["y"] = aligned ? 10 : 9;
          require(validate(ship.dump(), configured, schema).at("pass") == true,
                  "Both visitor placements are structurally valid");

          // Keep structural checking enabled while independently switching
          // the three dedicated docking checks.
          for (unsigned mask = 0; mask < 8; ++mask) {
            DockOptions options;
            options.portReachability = (mask & 1U) != 0;
            options.matchingAirlock = (mask & 2U) != 0;
            options.approachClearance = (mask & 4U) != 0;
            const auto report = dock_at_port(host, ship, configured, schema,
                                             options);
            const auto &result = report.at("data");
            const auto &checks = result.at("checks");
            const bool access_failure = options.portReachability && !has_bridge;
            const bool matching_failure = options.matchingAirlock && !aligned;
            const bool approach_failure = options.approachClearance && blocked;
            const bool pass = !access_failure && !matching_failure &&
                              !approach_failure;
            require(report.at("status") == (pass ? "PASS" : "FAIL") &&
                        report.at("pass") == pass &&
                        result.at("pending") == false &&
                        checks.at("a").at("status") == "PASS" &&
                        checks.at("a").at("details").at("structuralIssues").empty() &&
                        !has_issue(report, "pending_F21"),
                    "Relaxed ordinary structure cannot waive definite docking failures");

            const auto expect_check = [&](const char *key, bool enabled,
                                          bool succeeds) {
              const auto &check = checks.at(key);
              require(check.at("enabled") == enabled &&
                          check.at("status") ==
                              (!enabled ? "DISABLED" : succeeds ? "PASS" : "FAIL"),
                      std::string("Independent selected-port check ") + key);
            };
            expect_check("b", options.portReachability, has_bridge);
            expect_check("c", options.matchingAirlock, aligned);
            expect_check("d", options.approachClearance, !blocked);
            require(checks.at("b").at("details").at("crewReachable") == has_bridge &&
                        checks.at("c").at("details").at("alignedAirlockCount") ==
                            (aligned ? 1 : 0) &&
                        checks.at("d").at("details").at("approachClear") == !blocked &&
                        checks.at("d").at("details").at("exteriorOutward") == true,
                    "All measurements remain visible even when checks are disabled");

            const auto &issues = report.at("issues");
            for (const auto &[code, check, expected] :
                 std::array<std::tuple<const char *, const char *, bool>, 2>{{
                     {"dock_port_unreachable", "b", access_failure},
                     {"dock_blocked_approach", "d", approach_failure}}}) {
              const Json details = {{"check", check}, {"deck", 0}, {"moduleId", 5}};
              require(std::count_if(issues.begin(), issues.end(),
                                    [&](const Json &item) {
                        return item.at("code") == code;
                      }) == (expected ? 1 : 0),
                      "Each enabled host fault has exactly one dedicated issue");
              if (expected) {
                const auto found = std::find_if(issues.begin(), issues.end(),
                                               [&](const Json &item) {
                  return item.at("code") == code;
                });
                require(found->at("path") == path &&
                            found->at("severity") == "warning" &&
                            found->at("details") == details,
                        "Host docking findings preserve target ID, path and severity");
              }
            }
            require(has_issue(report, "dock_no_matching_airlock",
                              "/visitor/blueprint/decks") == matching_failure &&
                        std::none_of(issues.begin(), issues.end(),
                                     [](const Json &item) {
                          return item.at("severity") == "error";
                        }),
                    "Warning-only failures stay blocking without becoming structural errors");
          }
        }
      }
    }
  });
  suite.run("structural check covers host faults too", [&] {
    auto host = orthogonal_station();
    host["decks"][0]["floors"].erase("5,3");
    const auto report = dock_at_port(host, aligned_visitor(), active, schema);
    require(has_issue(report, "missing_floor",
                      "/host/blueprint/decks/0/modules/1") &&
                report.at("data").at("checks").at("a").at("status") == "FAIL",
            "Host structural faults must fail (a)");
    DockOptions options;
    options.structural = false;
    const auto disabled =
        dock_at_port(host, aligned_visitor(), active, schema, options);
    require(!has_issue(disabled, "missing_floor"),
            "Disabled (a) must miss host faults");
  });
  suite.run(
      "disabling structural leaves target access and approach active", [&] {
        for (const char check : {'b', 'd'}) {
          const auto input = fault(check);
          DockOptions options;
          options.structural = false;
          const auto report =
              dock_at_port(input.host, input.ship, active, schema, options);
          require(has_issue(report, input.code, input.path) &&
                      report.at("data")
                              .at("checks")
                              .at(std::string(1, check))
                              .at("status") == "FAIL",
                  "Target access/approach remains active without structural "
                  "checking");
        }
      });
  suite.run("target switches retain other modules' structural findings", [&] {
    for (const char check : {'b', 'd'}) {
      auto input = fault(check);
      const auto other_index = input.host.at("decks")[0].at("modules").size();
      add_module(input.host, "dockingPort", 11, 6, 3);
      if (check == 'b') {
        for (const auto &[x, y] :
             std::array<std::pair<int, int>, 3>{{{10, 6}, {11, 5}, {11, 7}}})
          add_module(input.host, "shuttleSeats", x, y);
      } else {
        fill_rectangle(input.host, 12, 9, 3, 1);
        fill_rectangle(input.host, 14, 6, 1, 3);
      }
      DockOptions options;
      disable(options, check);
      const auto report =
          dock_at_port(input.host, input.ship, active, schema, options);
      const std::string_view code =
          check == 'b' ? "unreachable_component" : "blocked_approach";
      require(!has_issue(report, code, input.path) &&
                  !has_issue(report, input.code),
              "Only the selected target's disabled finding must be suppressed");
      require(has_issue(report, code,
                        "/host/blueprint/decks/0/modules/" +
                            std::to_string(other_index)) &&
                  report.at("data").at("checks").at("a").at("status") == "FAIL",
              "An unselected target's structural fault must remain under (a)");
    }
  });
  suite.run("visitor airlock access belongs to structural rule severity",
            [&] { structural_airlock_fault(false, active, schema); });
  suite.run("visitor airlock clearance belongs to structural rule severity",
            [&] { structural_airlock_fault(true, active, schema); });
  suite.run("only an aligned spare can substitute for a blocked port airlock",
            [&] { spare_airlock_alignment_boundary(active, schema); });
  suite.run(
      "omitted port policy retains supplemental clearance severity and "
      "switches",
      [&] {
        auto data = airlock_without_part_clearance(active, schema).data();
        const auto station = orthogonal_station();
        auto ship = blocked_port_visitor();
        // The blocked candidate is aligned; the clear one is two cells away.
        add_module(ship, "airlock", 2, 8, 1);
        ship = aligned_visitor(std::move(ship));

        for (const auto *severity : {"error", "warning"}) {
          data["validation"]["checks"]["blocked_approach"]["severity"] =
              severity;
          const auto configured = load_rules(data.dump(), schema);
          auto old_data = data;
          old_data["docking"].erase("alignment");
          const auto legacy = load_rules(old_data.dump(), schema);
          require(
              configured.ok() && legacy.ok(),
              "Both explicit and older v4 rules load with the chosen severity");
          const auto standalone = validate(ship.dump(), *legacy.value, schema);
          require(standalone.at("pass") == true &&
                      !has_issue(standalone, "blocked_approach"),
                  "Ordinary validation accepts the independently clear spare");

          for (bool structural : {false, true}) {
            for (bool matching : {false, true}) {
              DockOptions options;
              options.structural = structural;
              options.matchingAirlock = matching;
              auto explicit_report = dock_at_port(
                  station, ship, *configured.value, schema, options);
              auto legacy_report =
                  dock_at_port(station, ship, *legacy.value, schema, options);
              require(explicit_report.at("rulesSha256") ==
                              configured.value->sha256() &&
                          legacy_report.at("rulesSha256") ==
                              legacy.value->sha256(),
                      "Each docking report identifies its own rules bytes");
              explicit_report.erase("rulesSha256");
              legacy_report.erase("rulesSha256");
              require(explicit_report == legacy_report,
                      "The fallback preserves supplemental findings and all "
                      "switch outcomes");
              const bool supplement = structural && matching;
              const bool pass =
                  !supplement || std::string_view(severity) == "warning";
              const auto &result = legacy_report.at("data");
              const auto &checks = result.at("checks");
              require(
                  legacy_report.at("pass") == pass &&
                      legacy_report.at("status") == (pass ? "PASS" : "FAIL") &&
                      result.at("pending") == false &&
                      checks.at("a").at("status") == (!structural ? "DISABLED"
                                                      : pass      ? "PASS"
                                                                  : "FAIL") &&
                      checks.at("b").at("status") == "PASS" &&
                      checks.at("c").at("status") ==
                          (matching ? "PASS" : "DISABLED") &&
                      checks.at("c").at("details").at("alignedAirlockCount") ==
                          1 &&
                      checks.at("d").at("status") == "PASS" &&
                      has_issue(legacy_report, "blocked_approach") ==
                          supplement &&
                      !has_issue(legacy_report, "pending_F21"),
                  "Older rules enforce only enabled checks at their active "
                  "severities");
              if (supplement)
                require_airlock_issue(legacy_report, "blocked_approach",
                                      severity, 3, 4);
            }
          }
        }
      });
  suite.run("ordinary clearance survives the transition to failed alignment",
            [&] { clearance_alignment_transition(active, schema); });
  suite.run("supplemental clearance warnings respect candidate filters",
            [&] { supplemental_warning_candidate_scope(active, schema); });
  suite.run("aligned port approach detects component-only obstruction",
            [&] { component_only_port_obstruction(active, schema); });
  suite.run("rotated aligned hatch clearance covers its complete outward face",
            [&] { rectangular_port_clearance(active, schema); });
  suite.run("one aligned airlock must satisfy both active structural rules",
            [&] { split_airlock_faults(active, schema); });
  suite.run("ordinary and supplemental clearance coexist by hatch path", [&] {
    auto data = active.data();
    Json relaxed_hatch;
    for (const auto &part : data.at("parts"))
      if (part.at("id") == "airlock")
        relaxed_hatch = part;
    require(relaxed_hatch.is_object(), "The stock hatch exists");
    relaxed_hatch["id"] = "testOptionalClearanceHatch";
    relaxed_hatch["name"] = "Optional clearance hatch";
    relaxed_hatch["clearApproach"] = false;
    data["parts"].push_back(relaxed_hatch);

    // Both blocked hatches face left. The second, unlike the first, is
    // exempt from ordinary part-level clearance. Extend the connected spur
    // one row to obstruct both while leaving their exterior faces open.
    auto ship = blocked_port_visitor();
    fill_rectangle(ship, 0, 6, 1, 1);
    const auto relaxed_id =
        add_module(ship, "testOptionalClearanceHatch", 2, 6, 1);
    const auto spare_id = add_module(ship, "airlock", 2, 8, 1);
    ship = aligned_visitor(std::move(ship));
    const auto station = orthogonal_station();

    for (const auto *severity : {"error", "warning"}) {
      const bool error = std::string_view(severity) == "error";
      data["validation"]["checks"]["blocked_approach"]["severity"] = severity;
      const auto configured = load_rules(data.dump(), schema);
      require(configured.ok(), "Mixed part clearance rules must load");
      const auto &rules = *configured.value;
      // The two blocked hatches at y=10 and y=11 align. The clear spare at
      // y=13 is outside the bound; moving it to y=12 makes it eligible.
      for (bool clear_aligned : {false, true}) {
        auto visitor = ship;
        auto &spare = visitor["decks"][0]["modules"].back();
        require(spare.at("id") == spare_id, "The spare keeps its module ID");
        spare["y"] = clear_aligned ? 12 : 13;

        const auto ordinary = validate(visitor.dump(), rules, schema);
        const auto clearance = [](const Json &item) {
          return item.at("code") == "blocked_approach";
        };
        const auto &ordinary_issues = ordinary.at("issues");
        const auto found = std::find_if(ordinary_issues.begin(),
                                        ordinary_issues.end(), clearance);
        require(ordinary.at("pass") == !error &&
                    std::count_if(ordinary_issues.begin(),
                                  ordinary_issues.end(), clearance) == 1 &&
                    found->at("path") == "/blueprint/decks/0/modules/3" &&
                    !has_issue(ordinary, "missing_airlock"),
                "Only the stock blocked hatch appears in ordinary validation");
        auto expected_ordinary = *found;
        expected_ordinary["path"] = "/visitor/blueprint/decks/0/modules/3";

        for (bool matching : {false, true}) {
          DockOptions options;
          options.matchingAirlock = matching;
          const auto report =
              dock_at_port(station, visitor, rules, schema, options);
          const auto &result = report.at("data");
          const auto &checks = result.at("checks");
          require(
              report.at("pass") == !error && result.at("pending") == false &&
                  checks.at("a").at("status") == (error ? "FAIL" : "PASS") &&
                  checks.at("b").at("status") == "PASS" &&
                  checks.at("c").at("status") ==
                      (matching ? "PASS" : "DISABLED") &&
                  checks.at("c").at("details").at("alignedAirlockCount") ==
                      (clear_aligned ? 3 : 2) &&
                  checks.at("d").at("status") == "PASS" &&
                  !has_issue(report, "dock_no_matching_airlock") &&
                  !has_issue(report, "pending_F21"),
              "The ordinary finding keeps its severity independently of "
              "alignment");
          const bool supplement = matching && (!error || !clear_aligned);
          const auto &nested =
              checks.at("a").at("details").at("structuralIssues");
          for (const auto *issues : {&report.at("issues"), &nested}) {
            require(std::count(issues->begin(), issues->end(),
                               expected_ordinary) == 1 &&
                        std::count_if(issues->begin(), issues->end(),
                                      clearance) == (supplement ? 2 : 1),
                    "An ordinary issue neither masks nor duplicates a "
                    "supplemental issue on a different hatch");
          }
          if (supplement)
            require_airlock_issue(report, "blocked_approach", severity, 5,
                                  relaxed_id);
        }
      }
    }
  });
  suite.run("aligned spare preserves an ordinarily blocked airlock error",
            [&] { ordinary_spare_airlock_fault(true, active, schema); });
  suite.run("aligned spare preserves an ordinarily unreachable airlock error",
            [&] { ordinary_spare_airlock_fault(false, active, schema); });
  suite.run("aligned port airlock requires access without a command station",
            [&] { port_airlock_without_command(active, schema); });
  suite.run("supplemental faults are distinct by code and module for ports only",
            [&] { overlapping_supplemental_faults(active, schema); });
  suite.run("host and visitor clearance findings use separate blueprint paths",
            [&] { host_visitor_clearance_collision(active, schema); });
  suite.run(
      "all docking switches preserve independent simultaneous port faults",
      [&] { simultaneous_port_faults(active, schema); });
  suite.run("port selection and diagnostics retain full-width module IDs",
            [&] { wide_module_identity(active, schema); });
  return suite.finish();
}
