#include "dock_test_support.hpp"

#include <array>

namespace {
using namespace dock_test;

// Real blueprints and public options isolate (c); no simulated structure or
// docking response is substituted. Full structural controls are tested below.
Json host(int rotation = 0) {
  auto result = blank("station");
  add_module(result, "dockingPort", 10, 10, rotation);
  return result;
}

Json ship(int x, int y, int rotation = 0) {
  auto result = blank();
  add_module(result, "airlock", x, y, rotation);
  result["decks"][0]["floors"][std::to_string(x) + "," + std::to_string(y)] = true;
  return result;
}

DockOptions isolated() {
  DockOptions options;
  options.structural = false;
  options.portReachability = false;
  options.approachClearance = false;
  return options;
}

Json run(const Json &station, const Json &visitor, const RulesSnapshot &rules,
         const SchemaSet &schemas, std::size_t deck = 0) {
  return dock(station.dump(), deck, 1, visitor.dump(), rules, schemas, isolated());
}

Json port_policy_details() {
  return {{"targetKind", "port"},
          {"sameDeck", true},
          {"singleAxis", true},
          {"referencePoint", "centres"},
          {"distanceMetric", "manhattan"},
          {"maximumDistanceCells", 1}};
}

void outcome(const Json &report, bool fits, std::size_t airlocks = 1,
             std::size_t interfaces = 1, std::size_t exterior = 1,
             std::size_t same_deck = 1, std::size_t aligned = 1) {
  require(report.at("operation") == "dock" && report.at("data").is_object(),
          "Public dock keeps inspectable data for a decided alignment");
  const auto &data = report.at("data");
  const auto &check = data.at("checks").at("c");
  require(check.at("enabled") == true &&
              check.at("status") == (fits ? "PASS" : "FAIL") &&
              report.at("pass") == fits &&
              report.at("status") == (fits ? "PASS" : "FAIL") &&
              data.at("pending") == false && !has_issue(report, "pending_F21"),
          "Luna, under owner delegation 2026-11-23, decides F03/F21");
  auto expected = port_policy_details();
  expected.update({{"airlockCount", airlocks},
                   {"compatibleInterfaceCount", interfaces},
                   {"exteriorOutwardCount", exterior},
                   {"sameDeckExteriorCount", same_deck},
                   {"alignedAirlockCount", aligned}});
  require(check.at("details") == expected,
          "All candidates and the exact active centre convention are observable");
  for (const auto *other : {"a", "b", "d"})
    require(data.at("checks").at(other).at("status") == "DISABLED",
            "Public switches isolate alignment without suppressing it");
  require(!data.contains("hangar"), "A port has no visitor size envelope");
  require(has_issue(report, "dock_no_matching_airlock") == !fits,
          "Only a resolved failure produces the matching-airlock diagnostic");
  if (!fits) {
    const auto found = std::find_if(report.at("issues").begin(),
                                  report.at("issues").end(), [](const Json &i) {
      return i.at("code") == "dock_no_matching_airlock";
    });
    auto details = port_policy_details();
    details.update({{"check", "c"}, {"interface", "standard"}});
    require(found->at("severity") == "error" &&
                found->at("path") == "/visitor/blueprint/decks" &&
                !found->at("message").get<std::string>().empty() &&
                found->at("details") == details,
            "Resolved errors retain exact path, severity and measurement policy");
  }
}

// Unlike outcome(), this checks a complete certification request. These
// fixtures have only compatible exterior candidates on the target deck, but
// the number and alignment of airlocks must be determined by their identity.
void certified_candidate_outcome(const Json &report, bool fits,
                                 int candidates) {
  const auto &data = report.at("data");
  const auto &checks = data.at("checks");
  auto details = port_policy_details();
  details.update({{"airlockCount", candidates},
                  {"compatibleInterfaceCount", candidates},
                  {"exteriorOutwardCount", candidates},
                  {"sameDeckExteriorCount", candidates},
                  {"alignedAirlockCount", fits ? 1 : 0}});
  require(
      report.at("pass") == fits &&
          report.at("status") == (fits ? "PASS" : "FAIL") &&
          data.at("pending") == false && !data.contains("hangar") &&
          checks.at("c").at("enabled") == true &&
          checks.at("c").at("status") == (fits ? "PASS" : "FAIL") &&
          checks.at("c").at("details") == details &&
          has_issue(report, "dock_no_matching_airlock") == !fits &&
          !has_issue(report, "pending_F21"),
      "Only qualifying visitor airlocks contribute to the alignment decision");
  for (const auto *other : {"a", "b", "d"})
    require(checks.at(other).at("enabled") == true &&
                checks.at(other).at("status") == "PASS",
            "Candidate identity must not change other docking checks");
}

RulesSnapshot changed_rules(Json data, const SchemaSet &schema) {
  auto loaded = load_rules(data.dump(), schema);
  require(loaded.ok(), "Coherent real modified rules load through public API");
  return std::move(*loaded.value);
}

void dimensions(Json &data, int port_w, int port_h, int air_w, int air_h) {
  for (auto &part : data["parts"]) {
    if (part.at("id") == "dockingPort") {
      part["w"] = port_w;
      part["h"] = port_h;
    }
    if (part.at("id") == "airlock") {
      part["w"] = air_w;
      part["h"] = air_h;
    }
  }
}
} // namespace

int main() {
  const auto schema = schemas();
  const auto active = rules(schema);
  const auto orthogonal = orthogonal_rules(active, schema);
  Suite suite;

  suite.run("stock port rejects half-cell displacement along both axes", [&] {
    // The port at (10,10) is centred at (11,11). Every visitor centred
    // 0.5 cells away in each direction fails even though the distances sum to 1.
    for (int rotation = 0; rotation < 4; ++rotation) {
      const auto station = host(rotation);
      for (int x : {10, 11})
        for (int y : {10, 11})
          outcome(run(station, ship(x, y, rotation), active, schema),
                  false, 1, 1, 1, 1, 0);
    }
  });
  suite.run("nearest stock airlocks fail only matching under default checks", [&] {
    const auto station = dock_test::station();
    require(validate(station.dump(), active, schema).at("pass") == true,
            "The unmodified stock 2x2 port belongs to a valid station");
    // At (6,10), the port centre is (7,11). Translate a complete valid
    // visitor, not just its hatch, to each of the four closest stock centres.
    auto expected = port_policy_details();
    expected.update({{"airlockCount", 1}, {"compatibleInterfaceCount", 1},
                     {"exteriorOutwardCount", 1}, {"sameDeckExteriorCount", 1},
                     {"alignedAirlockCount", 0}});
    for (int dx : {0, 1}) {
      for (int dy : {0, 1}) {
        auto visitor = blank();
        fill_rectangle(visitor, 6 + dx, 7 + dy, 10, 10);
        add_module(visitor, "cockpit", 7 + dx, 8 + dy);
        add_module(visitor, "microReactor", 9 + dx, 8 + dy);
        add_module(visitor, "microLifeSupport", 11 + dx, 8 + dy);
        add_module(visitor, "airlock", 6 + dx, 10 + dy, 1);
        add_module(visitor, "microEngine", 13 + dx, 15 + dy);
        require(validate(visitor.dump(), active, schema).at("pass") == true,
                "Every nearest visitor has independently valid structure and clearance");

        const auto report = dock_at_port(station, visitor, active, schema);
        const auto &data = report.at("data");
        const auto &checks = data.at("checks");
        require(report.at("pass") == false && report.at("status") == "FAIL" &&
                    data.at("pending") == false && !data.contains("hangar") &&
                    checks.at("c").at("enabled") == true &&
                    checks.at("c").at("status") == "FAIL" &&
                    checks.at("c").at("details") == expected &&
                    has_issue(report, "dock_no_matching_airlock",
                              "/visitor/blueprint/decks") &&
                    !has_issue(report, "pending_F21"),
                "Half-cell displacement on both axes prevents stock port docking");
        for (const auto *other : {"a", "b", "d"})
          require(checks.at(other).at("enabled") == true &&
                      checks.at(other).at("status") == "PASS",
                  "Only alignment fails on the nearest stock placements");

        DockOptions options;
        options.matchingAirlock = false;
        const auto disabled = dock_at_port(station, visitor, active, schema, options);
        const auto &disabled_checks = disabled.at("data").at("checks");
        require(disabled.at("pass") == true &&
                    disabled.at("data").at("pending") == false &&
                    disabled_checks.at("c").at("status") == "DISABLED" &&
                    disabled_checks.at("c").at("details") == expected &&
                    !has_issue(disabled, "dock_no_matching_airlock") &&
                    !has_issue(disabled, "pending_F21"),
                "Switching off matching alone permits each stock placement");
        for (const auto *other : {"a", "b", "d"})
          require(disabled_checks.at(other) == checks.at(other),
                  "Disabling matching does not alter the other measured checks");
      }
    }
  });
  suite.run("fractional axial centre offsets certify complete ships", [&] {
    // Keep the stock 2x2 port centred at (7,11), but use a 2x1 airlock.
    // Rotating it to face left gives a 1x2 footprint; leaving it facing
    // down gives a 2x1 footprint. The entire hull is translated in each
    // case so the half-cell alignment boundary is the only changing check.
    auto data = active.data();
    dimensions(data, 2, 2, 2, 1);
    const auto rectangular = changed_rules(data, schema);
    const auto station = dock_test::station();
    require(validate(station.dump(), rectangular, schema).at("pass") == true,
            "The station remains structurally valid with the rectangular hatch");

    struct Offset {
      int axial;
      int cross;
      bool fits;
    };
    // Along the fractional axis, origins 6/7 (or 10/11) put the
    // centres at +/-0.5 cells; origins 5/8 (or 9/12) put them at
    // +/-1.5 cells. Moving one cell on the other axis makes a diagonal.
    constexpr std::array<Offset, 6> placements{{
        {0, 0, true}, {1, 0, true}, {-1, 0, false}, {2, 0, false},
        {0, -1, false}, {1, 1, false},
    }};
    for (bool left_facing : {true, false}) {
      for (const auto &[axial, cross, fits] : placements) {
        const int dx = left_facing ? axial : cross;
        const int dy = left_facing ? cross : axial;
        auto visitor = blank();
        // Put the rotated hatch on the left edge, or the unrotated hatch
        // on the bottom edge of a complete rectangular visitor.
        if (left_facing) {
          fill_rectangle(visitor, 6 + dx, 7 + dy, 10, 10);
          add_module(visitor, "cockpit", 7 + dx, 8 + dy);
          add_module(visitor, "microReactor", 9 + dx, 8 + dy);
          add_module(visitor, "microLifeSupport", 11 + dx, 8 + dy);
          add_module(visitor, "microEngine", 13 + dx, 15 + dy);
        } else {
          fill_rectangle(visitor, 3 + dx, 1 + dy, 10, 10);
          add_module(visitor, "cockpit", 4 + dx, 2 + dy);
          add_module(visitor, "microReactor", 6 + dx, 2 + dy);
          add_module(visitor, "microLifeSupport", 8 + dx, 2 + dy);
          add_module(visitor, "microEngine", 10 + dx, 9 + dy);
        }
        add_module(visitor, "airlock", 6 + dx, 10 + dy,
                   left_facing ? 1 : 0);
        require(validate(visitor.dump(), rectangular, schema).at("pass") == true,
                "Each half-cell placement retains reachable, clear systems");
        const auto report = dock_at_port(station, visitor, rectangular, schema);
        certified_candidate_outcome(report, fits, 1);

        DockOptions options;
        options.matchingAirlock = false;
        const auto disabled = dock_at_port(station, visitor, rectangular, schema,
                                           options);
        const auto &checks = report.at("data").at("checks");
        const auto &disabled_checks = disabled.at("data").at("checks");
        require(disabled.at("pass") == true &&
                    disabled.at("data").at("pending") == false &&
                    disabled_checks.at("c").at("enabled") == false &&
                    disabled_checks.at("c").at("status") == "DISABLED" &&
                    disabled_checks.at("c").at("details") == checks.at("c").at("details") &&
                    !has_issue(disabled, "dock_no_matching_airlock") &&
                    !has_issue(disabled, "pending_F21"),
                "Disabling matching preserves the measured fractional boundary");
        for (const auto *other : {"a", "b", "d"})
          require(disabled_checks.at(other) == checks.at(other),
                  "Fractional alignment is independent of the other F18 checks");
      }
    }
  });
  suite.run("one cell is inclusive only along a shared row or column", [&] {
    auto data = active.data();
    dimensions(data, 2, 2, 2, 2);
    const auto configured = changed_rules(data, schema);
    // Equal footprints make origin offsets exact centre offsets.
    struct Placement {
      int dx;
      int dy;
      bool fits;
    };
    constexpr std::array<Placement, 13> placements{{
        {0, 0, true}, {-1, 0, true}, {1, 0, true}, {0, -1, true}, {0, 1, true},
        {-2, 0, false}, {2, 0, false}, {0, -2, false}, {0, 2, false},
        {-1, -1, false}, {-1, 1, false}, {1, -1, false}, {1, 1, false}}};
    const auto station = host();
    for (const auto &[dx, dy, fits] : placements)
      outcome(run(station, ship(10 + dx, 10 + dy), configured, schema),
              fits, 1, 1, 1, 1, fits ? 1 : 0);
  });
  suite.run("port centre distance stays exact in cells with changed numeric rules", [&] {
    auto data = active.data();
    data["numeric"]["epsilon"] = 0.75;
    data["cellSizeM"] = 3;
    data["floor"]["cellSizeM"] = 3;
    const auto station = host();

    dimensions(data, 1, 1, 1, 1);
    const auto single_cell = changed_rules(data, schema);
    outcome(run(station, ship(10, 11), single_cell, schema), true);

    // With a taller airlock the centre offsets are 0.5 and 1.5 cells.
    // The latter is outside the limit even though its excess is below epsilon.
    dimensions(data, 1, 1, 1, 2);
    const auto tall_airlock = changed_rules(data, schema);
    outcome(run(station, ship(10, 10), tall_airlock, schema), true);
    outcome(run(station, ship(10, 11), tall_airlock, schema), false, 1, 1, 1, 1, 0);
  });
  suite.run("same deck uses array index rather than label or candidate centre", [&] {
    auto station = host();
    auto visitor = ship(10, 10);
    const auto empty = blank().at("decks")[0];
    station["decks"].insert(station["decks"].begin(), empty);
    outcome(run(station, visitor, orthogonal, schema, 1), false, 1, 1, 1, 0, 0);
    visitor["decks"].insert(visitor["decks"].begin(), empty);
    visitor["decks"][1]["name"] = "A different deck label";
    outcome(run(station, visitor, orthogonal, schema, 1), true);
    // Target0/visitor1 exercises the opposite direction of the deck comparison.
    outcome(run(host(), visitor, orthogonal, schema), false, 1, 1, 1, 0, 0);
  });
  suite.run("upper port requires deck and distance to match on one airlock", [&] {
    const auto add_upper_deck = [](Json &design, std::string_view part, int y,
                                   int rotation) {
      add_module(design, "ladder", 8, 10);
      auto upper = blank();
      upper["nextId"] = design.at("nextId");
      fill_rectangle(upper, 6, 10, 3, y - 10 + 1);
      add_module(upper, "ladder", 8, 10);
      const auto id = add_module(upper, part, 6, y, rotation);
      design["nextId"] = upper.at("nextId");
      design["decks"].push_back(std::move(upper["decks"][0]));
      return id;
    };

    auto station = orthogonal_station();
    const auto upper_port = add_upper_deck(station, "dockingPort", 11, 0);
    require(validate(station.dump(), orthogonal, schema).at("pass") == true,
            "The two station ports have clear approaches and crew routes");

    auto visitor = aligned_visitor();
    visitor["decks"][0]["modules"][3]["y"] = 11;
    add_upper_deck(visitor, "airlock", 13, 1);
    require(dock_at_port(station, visitor, orthogonal, schema).at("pass") == true,
            "The lower port can use the coincident lower-deck airlock");

    const auto check_upper_port = [&](bool fits) {
      require(validate(visitor.dump(), orthogonal, schema).at("pass") == true,
              "Both visitor decks remain structurally valid and connected");
      const auto report = dock(station.dump(), 1, upper_port, visitor.dump(),
                               orthogonal, schema);
      const auto &data = report.at("data");
      const auto &target = data.at("target");
      const auto &checks = data.at("checks");
      require(target.at("deck") == 1 && target.at("moduleId") == upper_port,
              "The upper-deck port remains the selected target");
      require(checks.at("a").at("status") == "PASS" &&
                  checks.at("b").at("status") == "PASS" &&
                  checks.at("d").at("status") == "PASS",
              "Structure, crew access and clearance pass on both placements");
      auto details = port_policy_details();
      details.update({{"airlockCount", 2}, {"compatibleInterfaceCount", 2},
                      {"exteriorOutwardCount", 2}, {"sameDeckExteriorCount", 1},
                      {"alignedAirlockCount", fits ? 1 : 0}});
      require(checks.at("c").at("details") == details &&
                  checks.at("c").at("status") == (fits ? "PASS" : "FAIL") &&
                  report.at("pass") == fits && data.at("pending") == false &&
                  has_issue(report, "dock_no_matching_airlock") == !fits &&
                  !has_issue(report, "pending_F21"),
              "Only the upper airlock can qualify at the selected port");
    };

    check_upper_port(false); // Coincident below, two cells away on target deck.
    visitor["decks"][1]["modules"][1]["y"] = 12;
    check_upper_port(true); // One cell away on the target deck.

    // Keep the upper airlock exterior and aligned, but obstruct its leftward
    // approach beyond the immediately adjacent cell. The clear lower airlock
    // remains a valid standalone spare, not a substitute for the upper port.
    auto &upper_floors = visitor["decks"][1]["floors"];
    for (const auto *cell : {"5,10", "4,10", "4,11", "4,12"})
      upper_floors[cell] = true;
    auto relaxed_data = orthogonal.data();
    for (auto &part : relaxed_data["parts"])
      if (part.at("id") == "airlock")
        part["clearApproach"] = false;
    const auto relaxed = changed_rules(relaxed_data, schema);
    const auto standalone = validate(visitor.dump(), relaxed, schema);
    require(standalone.at("pass") == true &&
                !has_issue(standalone, "blocked_approach"),
            "The connected upper-deck spur permits standalone validation under relaxed part rules");

    const auto upper_report = dock(station.dump(), 1, upper_port,
                                   visitor.dump(), relaxed, schema);
    const auto &upper_data = upper_report.at("data");
    const auto &upper_checks = upper_data.at("checks");
    require(upper_report.at("pass") == false &&
                upper_data.at("pending") == false &&
                upper_checks.at("a").at("status") == "FAIL" &&
                upper_checks.at("b").at("status") == "PASS" &&
                upper_checks.at("c").at("status") == "PASS" &&
                upper_checks.at("c").at("details").at("alignedAirlockCount") == 1 &&
                upper_checks.at("d").at("status") == "PASS" &&
                !has_issue(upper_report, "dock_no_matching_airlock"),
            "A clear lower-deck airlock cannot satisfy upper-port structural clearance");
    const auto upper_airlock_id = visitor.at("decks").at(1).at("modules").at(1).at("id");
    const auto require_upper_issue = [&](const Json &report, std::size_t index) {
      const auto path = "/visitor/blueprint/decks/1/modules/" + std::to_string(index);
      const Json details = {{"deck", 1}, {"moduleId", upper_airlock_id},
                            {"rule", "/validation/checks/blocked_approach"}};
      const auto &structural = report.at("data").at("checks").at("a")
                                   .at("details").at("structuralIssues");
      for (const auto *issues : {&report.at("issues"), &structural}) {
        const auto matches = [&](const Json &item) {
          return item.at("code") == "blocked_approach";
        };
        const auto found = std::find_if(issues->begin(), issues->end(), matches);
        require(found != issues->end() &&
                    std::count_if(issues->begin(), issues->end(), matches) == 1 &&
                    found->at("path") == path && found->at("severity") == "error" &&
                    found->at("details") == details,
                "Exactly one supplemental finding identifies the upper airlock by deck, module and array path");
      }
    };
    require_upper_issue(upper_report, 1);

    const auto lower_report = dock_at_port(station, visitor, relaxed, schema);
    require(lower_report.at("pass") == true &&
                !has_issue(lower_report, "blocked_approach"),
            "Selecting the lower port must not supplement errors for the unmatched upper airlock");
    DockOptions options;
    options.matchingAirlock = false;
    const auto disabled = dock(station.dump(), 1, upper_port, visitor.dump(),
                               relaxed, schema, options);
    require(disabled.at("pass") == true &&
                disabled.at("data").at("checks").at("a").at("status") == "PASS" &&
                disabled.at("data").at("checks").at("c").at("status") == "DISABLED" &&
                !has_issue(disabled, "blocked_approach"),
            "Disabling alignment removes the upper airlock's supplemental fault");

    auto &upper_modules = visitor["decks"][1]["modules"];
    std::reverse(upper_modules.begin(), upper_modules.end());
    const auto reordered = dock(station.dump(), 1, upper_port, visitor.dump(),
                                relaxed, schema);
    require(reordered.at("pass") == false &&
                reordered.at("data").at("checks").at("c") == upper_checks.at("c"),
            "Module order changes neither the upper alignment nor its structural failure");
    require_upper_issue(reordered, 0);

    // Move the still-blocked upper airlock outside the one-cell limit while
    // keeping its floor, exterior and crew access intact. With no aligned
    // candidates, (c) alone should fail; (a) must not supplement a fault.
    upper_modules[0]["y"] = 13;
    for (const auto *cell : {"4,13", "6,13", "7,13", "8,13"})
      upper_floors[cell] = true;
    require(validate(visitor.dump(), relaxed, schema).at("pass") == true,
            "The out-of-range blocked airlock still permits ordinary validation");
    const auto out_of_range = dock(station.dump(), 1, upper_port, visitor.dump(),
                                   relaxed, schema);
    const auto &out_checks = out_of_range.at("data").at("checks");
    require(out_of_range.at("pass") == false &&
                out_of_range.at("data").at("pending") == false &&
                out_checks.at("a").at("status") == "PASS" &&
                out_checks.at("c").at("status") == "FAIL" &&
                out_checks.at("c").at("details").at("sameDeckExteriorCount") == 1 &&
                out_checks.at("c").at("details").at("alignedAirlockCount") == 0 &&
                has_issue(out_of_range, "dock_no_matching_airlock") &&
                !has_issue(out_of_range, "blocked_approach"),
            "An empty aligned set does not synthesize an ordinary structural error");
  });
  suite.run("port alignment and clearance use only the candidate's deck", [&] {
    auto station = orthogonal_station();
    auto visitor = aligned_visitor();
    const auto add_upper_deck = [](Json &design, bool is_station) {
      // The lower hull already supports this paired ladder and contains
      // floor cells in the upper docking component's outward projection.
      add_module(design, "ladder", 10, 8);
      auto upper = blank();
      upper["nextId"] = design.at("nextId");
      if (is_station)
        fill_rectangle(upper, 8, 7, 3, 3);
      else
        fill_rectangle(upper, 8, 8, 3, 3);
      add_module(upper, "ladder", 10, 8);
      const auto id = is_station ? add_module(upper, "dockingPort", 8, 9)
                                 : add_module(upper, "airlock", 8, 10, 1);
      design["nextId"] = upper.at("nextId");
      design["decks"].push_back(std::move(upper["decks"][0]));
      return id;
    };
    // Even solid components below the upper port and hatch must not act
    // as obstacles on the upper deck.
    add_module(station, "shuttleSeats", 8, 10);
    add_module(visitor, "shuttleSeats", 7, 10);
    const auto port_id = add_upper_deck(station, true);
    const auto hatch_id = add_upper_deck(visitor, false);

    require(validate(station.dump(), orthogonal, schema).at("pass") == true &&
                validate(visitor.dump(), orthogonal, schema).at("pass") == true,
            "Overlapping deck projections do not obstruct either upper part");
    auto data = orthogonal.data();
    for (auto &part : data.at("parts"))
      if (part.at("id") == "airlock")
        part["clearApproach"] = false;
    const auto relaxed = changed_rules(data, schema);

    // (8.5,9.5) and (8.5,10.5) are axially one cell apart. The lower
    // deck has hull and seats in their outward projections; the upper
    // deck has no such obstruction. Later, add the very same projected
    // floor cells to the upper deck to distinguish the two cases.
    const auto check = [&](const Json &ship, const RulesSnapshot &rules,
                           bool exterior, bool clear) {
      require(validate(ship.dump(), rules, schema).at("pass") == true,
              "The lower usable hatch preserves ordinary visitor validity");
      const auto report =
          dock(station.dump(), 1, port_id, ship.dump(), rules, schema);
      const auto &result = report.at("data");
      const auto &checks = result.at("checks");
      auto expected = port_policy_details();
      expected.update({{"airlockCount", 2},
                       {"compatibleInterfaceCount", 2},
                       {"exteriorOutwardCount", exterior ? 2 : 1},
                       {"sameDeckExteriorCount", exterior ? 1 : 0},
                       {"alignedAirlockCount", exterior ? 1 : 0}});
      const bool pass = exterior && clear;
      const bool supplemental = exterior && !clear;
      require(report.at("pass") == pass &&
                  report.at("status") == (pass ? "PASS" : "FAIL") &&
                  result.at("pending") == false &&
                  result.at("target").at("deck") == 1 &&
                  result.at("target").at("moduleId") == port_id &&
                  checks.at("c").at("status") == (exterior ? "PASS" : "FAIL") &&
                  checks.at("c").at("details") == expected &&
                  checks.at("a").at("status") ==
                      (supplemental ? "FAIL" : "PASS") &&
                  checks.at("b").at("status") == "PASS" &&
                  checks.at("d").at("status") == "PASS" &&
                  checks.at("d").at("details").at("exteriorOutward") == true &&
                  has_issue(report, "dock_no_matching_airlock") == !exterior &&
                  !has_issue(report, "pending_F21"),
              "Only same-deck obstruction changes the definite port decision");
      const auto &nested = checks.at("a").at("details").at("structuralIssues");
      for (const auto *issues : {&report.at("issues"), &nested}) {
        const auto blocked = [](const Json &issue) {
          return issue.at("code") == "blocked_approach";
        };
        require(std::count_if(issues->begin(), issues->end(), blocked) ==
                    (supplemental ? 1 : 0),
                "Only an aligned, obstructed upper hatch gets a supplement");
        if (supplemental) {
          const auto found =
              std::find_if(issues->begin(), issues->end(), blocked);
          const Json details = {
              {"deck", 1},
              {"moduleId", hatch_id},
              {"rule", "/validation/checks/blocked_approach"}};
          require(found->at("path") == "/visitor/blueprint/decks/1/modules/1" &&
                      found->at("severity") == "error" &&
                      found->at("details") == details,
                  "The supplement identifies only the selected-deck hatch");
        }
      }
      require(dock_at_port(station, ship, rules, schema).at("pass") == true,
              "The lower port still certifies through its own clear hatch");
    };
    check(visitor, orthogonal, true, true);
    check(visitor, relaxed, true, true);
    auto &upper_floors = visitor["decks"][1]["floors"];
    for (const auto *cell : {"7,9", "6,9", "6,10"})
      upper_floors[cell] = true;
    check(visitor, relaxed, true, false); // Farther blockage, exterior intact.
    upper_floors["7,10"] = true;
    check(visitor, relaxed, false, false); // Immediately outward face blocked.
  });
  suite.run("upper port geometry cannot replace a paired crew ladder", [&] {
    auto station = orthogonal_station();
    auto visitor = aligned_visitor();
    const auto add_upper_deck = [](Json &design, bool is_station) {
      add_module(design, "ladder", 8, 10);
      auto upper = blank();
      upper["nextId"] = design.at("nextId");
      fill_rectangle(upper, 6, 10, 3, 2);
      add_module(upper, "ladder", 8, 10);
      const auto id = is_station ? add_module(upper, "dockingPort", 6, 11)
                                 : add_module(upper, "airlock", 6, 11, 1);
      design["nextId"] = upper.at("nextId");
      design["decks"].push_back(std::move(upper["decks"][0]));
      return id;
    };
    const auto port_id = add_upper_deck(station, true);
    const auto hatch_id = add_upper_deck(visitor, false);

    // The lower hatch is a usable spare, but only the coincident upper
    // hatch matches this port. Its crew route depends on the paired ladder.
    const auto baseline =
        dock(station.dump(), 1, port_id, visitor.dump(), orthogonal, schema);
    auto expected = port_policy_details();
    expected.update({{"airlockCount", 2}, {"compatibleInterfaceCount", 2},
                     {"exteriorOutwardCount", 2}, {"sameDeckExteriorCount", 1},
                     {"alignedAirlockCount", 1}});
    const auto &baseline_checks = baseline.at("data").at("checks");
    require(baseline.at("pass") == true &&
                baseline_checks.at("c").at("details") == expected,
            "Paired ladders give the aligned upper hatch a real crew route");

    // Move just the upper ladder one row; floor support, docking geometry,
    // outward faces and the host's own crew route remain unchanged.
    visitor["decks"][1]["modules"][0]["y"] = 11;
    auto data = orthogonal.data();
    auto &rule_checks = data["validation"]["checks"];
    rule_checks["unpaired_ladder"]["severity"] = "warning";
    rule_checks["disconnected_hull"]["severity"] = "warning";

    for (bool access_error : {true, false}) {
      const auto *severity = access_error ? "error" : "warning";
      rule_checks["unreachable_component"]["severity"] = severity;
      const auto configured = changed_rules(data, schema);
      const auto ordinary = validate(visitor.dump(), configured, schema);
      require(ordinary.at("pass") == !access_error,
              "Broken ladder access has the active structural severity");
      const auto &ordinary_issues = ordinary.at("issues");
      const auto verify = [&](std::string_view code, std::string_view path,
                              std::string_view level, const Json &details) {
        const auto matches = [&](const Json &item) {
          return item.at("code") == code && item.at("path") == path;
        };
        const auto found = std::find_if(ordinary_issues.begin(),
                                        ordinary_issues.end(), matches);
        require(found != ordinary_issues.end() &&
                    std::count_if(ordinary_issues.begin(),
                                  ordinary_issues.end(), matches) == 1 &&
                    found->at("severity") == level &&
                    found->at("details") == details,
                "Ordinary crew diagnostic retains its identity and rule");
      };
      verify("unreachable_component", "/blueprint/decks/1/modules/1",
             severity, {{"deck", 1}, {"moduleId", hatch_id},
                        {"rule", "/validation/checks/unreachable_component"}});
      verify("disconnected_hull", "/blueprint/decks/1/floors", "warning",
             {{"deck", 1}, {"components", 1}, {"isolatedCells", 6},
              {"rule", "/validation/checks/disconnected_hull"}});
      const auto crew_finding = [](const Json &item) {
        return item.at("code") == "unpaired_ladder" ||
               item.at("code") == "disconnected_hull" ||
               item.at("code") == "unreachable_component";
      };
      Json expected_issues = Json::array();
      for (auto item : ordinary_issues) {
        if (crew_finding(item)) {
          item["path"] = "/visitor" + item.at("path").get<std::string>();
          expected_issues.push_back(std::move(item));
        }
      }
      require(expected_issues.size() == 5,
              "Two unpaired ladders, isolated floors and two unreachable "
              "upper modules are the only ordinary faults");

      for (bool matching : {true, false}) {
        DockOptions options;
        options.matchingAirlock = matching;
        const auto report = dock(station.dump(), 1, port_id, visitor.dump(),
                                 configured, schema, options);
        const auto &result = report.at("data");
        const auto &checks = result.at("checks");
        require(report.at("pass") == !access_error &&
                    result.at("pending") == false &&
                    checks.at("a").at("status") ==
                        (access_error ? "FAIL" : "PASS") &&
                    checks.at("b") == baseline_checks.at("b") &&
                    checks.at("d") == baseline_checks.at("d") &&
                    checks.at("c").at("status") ==
                        (matching ? "PASS" : "DISABLED") &&
                    checks.at("c").at("details") == expected,
                "A broken visitor ladder cannot change the resolved geometric "
                "match or the independent host checks");
        Json public_crew_issues = Json::array();
        for (const auto &item : report.at("issues"))
          if (crew_finding(item))
            public_crew_issues.push_back(item);
        require(public_crew_issues == expected_issues &&
                    checks.at("a").at("details").at("structuralIssues") ==
                        expected_issues &&
                    !has_issue(report, "dock_no_matching_airlock") &&
                    !has_issue(report, "pending_F21"),
                "Matching neither removes nor duplicates ordinary upper-deck "
                "access, ladder and hull findings");
      }
    }
    visitor["decks"][1]["modules"][0]["y"] = 10;
    require(dock(station.dump(), 1, port_id, visitor.dump(), orthogonal,
                 schema) == baseline,
            "Repairing only the ladder restores the original docking result");
  });
  suite.run("ports use the last allowed deck without a hangar deck cap", [&] {
    const auto max_decks =
        orthogonal.data().at("limits").at("maxDecks").get<std::size_t>();
    require(max_decks == 5, "The active blueprint limit permits five decks");
    const auto top = max_decks - 1;

    // Each added deck shares a ladder coordinate with its neighbors. The
    // whole stack is usable, rather than relying on disabled structural checks
    // to exercise a high deck index. All upper decks have identical labels.
    auto station = orthogonal_station();
    auto visitor = aligned_visitor();
    add_module(station, "ladder", 8, 10);
    add_module(visitor, "ladder", 8, 10);
    std::uint64_t upper_port = 0;
    for (std::size_t deck = 1; deck < max_decks; ++deck) {
      auto upper_host = blank("station");
      upper_host["nextId"] = station.at("nextId");
      fill_rectangle(upper_host, 6, 10, 3, 2);
      add_module(upper_host, "ladder", 8, 10);
      if (deck == top)
        upper_port = add_module(upper_host, "dockingPort", 6, 11);
      station["nextId"] = upper_host.at("nextId");
      station["decks"].push_back(upper_host.at("decks")[0]);

      auto upper_visitor = blank();
      upper_visitor["nextId"] = visitor.at("nextId");
      fill_rectangle(upper_visitor, 6, 10, 3, 4);
      add_module(upper_visitor, "ladder", 8, 10);
      if (deck == top - 1)
        add_module(upper_visitor, "airlock", 6, 11, 1); // Coincident, wrong deck.
      if (deck == top)
        add_module(upper_visitor, "airlock", 6, 13, 1); // Two cells away.
      visitor["nextId"] = upper_visitor.at("nextId");
      visitor["decks"].push_back(upper_visitor.at("decks")[0]);
    }
    require(validate(station.dump(), orthogonal, schema).at("pass") == true,
            "The five-deck station has valid structure and a reachable top port");

    const auto check_port = [&](const Json &host, std::size_t deck,
                                std::uint64_t port, const Json &ship, bool fits,
                                int candidates, int same_deck) {
      require(validate(ship.dump(), orthogonal, schema).at("pass") == true,
              "Visitor ladder routes and exterior airlocks remain valid");
      const auto report = dock(host.dump(), deck, port, ship.dump(), orthogonal,
                               schema);
      const auto &data = report.at("data");
      const auto &checks = data.at("checks");
      auto details = port_policy_details();
      details.update({{"airlockCount", candidates},
                      {"compatibleInterfaceCount", candidates},
                      {"exteriorOutwardCount", candidates},
                      {"sameDeckExteriorCount", same_deck},
                      {"alignedAirlockCount", fits ? 1 : 0}});
      require(data.at("target").at("deck") == deck &&
                  data.at("target").at("moduleId") == port &&
                  checks.at("c").at("enabled") == true &&
                  checks.at("c").at("status") == (fits ? "PASS" : "FAIL") &&
                  checks.at("c").at("details") == details &&
                  report.at("pass") == fits &&
                  report.at("status") == (fits ? "PASS" : "FAIL") &&
                  data.at("pending") == false &&
                  !data.contains("hangar") &&
                  has_issue(report, "dock_no_matching_airlock",
                            "/visitor/blueprint/decks") == !fits &&
                  !has_issue(report, "pending_F21") &&
                  !has_issue(report, "dock_hangar_deck_limit"),
              "Only actual same-index centres determine port alignment, "
              "even above the stock hangar deck limit");
      for (const auto *other : {"a", "b", "d"})
        require(checks.at(other).at("enabled") == true &&
                    checks.at(other).at("status") == "PASS",
                "Every other default docking check remains satisfied");
    };

    check_port(station, top, upper_port, visitor, false, 3, 1);
    visitor["decks"][top]["modules"].back()["y"] = 12;
    check_port(station, top, upper_port, visitor, true, 3, 1);
    visitor["decks"][top]["modules"].back()["y"] = 13;

    // The penultimate deck still has the coincident candidate. Removing
    // the last deck must yield a definite mismatch, not reuse that candidate.
    auto shorter = visitor;
    shorter["decks"].erase(shorter["decks"].end() - 1);
    check_port(station, top, upper_port, shorter, false, 2, 0);

    // Swapping two identical-label decks preserves their ladder stack and
    // all modules. Only the array index of each top candidate changes.
    std::swap(visitor["decks"][top - 1], visitor["decks"][top]);
    check_port(station, top, upper_port, visitor, true, 3, 1);
    check_port(orthogonal_station(), 0, 5, visitor, true, 3, 1);
  });
  suite.run("identical port centres retain deck and interface identity", [&] {
    auto station = orthogonal_station();
    auto visitor = aligned_visitor();
    // Both ports have centre (6.5,11.5), both hatches centre (6.5,10.5).
    // Crew routes are connected through paired ladders, so only the selected
    // target's deck and interface can distinguish the two legal matches.
    const auto upper_deck = [](Json &design, std::string_view part,
                               int y, int rotation) {
      add_module(design, "ladder", 8, 10);
      auto upper = blank();
      upper["nextId"] = design.at("nextId");
      fill_rectangle(upper, 6, 10, 3, 2);
      add_module(upper, "ladder", 8, 10);
      const auto id = add_module(upper, part, 6, y, rotation, "cargo");
      design["nextId"] = upper.at("nextId");
      design["decks"].push_back(std::move(upper["decks"][0]));
      return id;
    };
    const auto upper_port = upper_deck(station, "dockingPort", 11, 0);
    upper_deck(visitor, "airlock", 10, 1);
    require(validate(station.dump(), orthogonal, schema).at("pass") == true,
            "Both coincident station ports are clear and reachable");

    const auto check_target = [&](std::size_t deck, std::uint64_t port,
                                  std::string_view interface, bool fits) {
      const auto report = dock(station.dump(), deck, port, visitor.dump(),
                               orthogonal, schema);
      const auto &data = report.at("data");
      const auto &checks = data.at("checks");
      const Json expected_target = {{"deck", deck}, {"moduleId", port},
                                    {"kind", "port"}, {"interface", interface}};
      auto details = port_policy_details();
      details.update({{"airlockCount", 2}, {"compatibleInterfaceCount", 1},
                      {"exteriorOutwardCount", 1},
                      {"sameDeckExteriorCount", fits ? 1 : 0},
                      {"alignedAirlockCount", fits ? 1 : 0}});
      require(data.at("target") == expected_target &&
                  checks.at("c").at("status") == (fits ? "PASS" : "FAIL") &&
                  checks.at("c").at("enabled") == true &&
                  checks.at("c").at("details") == details &&
                  data.at("pending") == false && report.at("pass") == fits &&
                  report.at("status") == (fits ? "PASS" : "FAIL") &&
                  !has_issue(report, "pending_F21"),
              "Only the selected port's interface and array deck may qualify");
      for (const auto *other : {"a", "b", "d"})
        require(checks.at(other).at("status") == "PASS",
                "The connected two-deck fixtures have no other docking fault");
      const auto &issues = report.at("issues");
      const auto matching = [&](const Json &item) {
        return item.at("code") == "dock_no_matching_airlock";
      };
      require(std::count_if(issues.begin(), issues.end(), matching) ==
                  (fits ? 0 : 1),
              "Each definite mismatch contributes exactly one matching error");
      if (!fits) {
        const auto found = std::find_if(issues.begin(), issues.end(), matching);
        auto expected = port_policy_details();
        expected.update({{"check", "c"}, {"interface", interface}});
        require(found->at("details") == expected &&
                    found->at("severity") == "error" &&
                    found->at("path") == "/visitor/blueprint/decks",
                "The mismatch names the selected target's own interface");
      }
    };

    for (bool swapped : {false, true}) {
      visitor["decks"][0]["modules"][3]["interface"] =
          swapped ? "cargo" : "standard";
      visitor["decks"][1]["modules"][1]["interface"] =
          swapped ? "standard" : "cargo";
      require(validate(visitor.dump(), orthogonal, schema).at("pass") == true,
              "Swapping valid interfaces cannot change ordinary structure");
      check_target(0, 5, "standard", !swapped);
      check_target(1, upper_port, "cargo", !swapped);
    }

    // Both IDs exist, but a mismatched (deck, id) pair is not a target.
    // Nor may the lookup fall back to an existing port on an absent deck.
    for (const auto &[deck, id] :
         std::array<std::pair<std::size_t, std::uint64_t>, 3>{{
             {0, upper_port}, {1, 5}, {2, upper_port}}}) {
      for (bool disabled : {false, true}) {
        DockOptions options;
        if (disabled)
          options = {false, false, false, false};
        const auto report = dock(station.dump(), deck, id, visitor.dump(),
                                 orthogonal, schema, options);
        require(report.at("pass") == false && report.at("status") == "FAIL" &&
                    report.at("data").is_null() &&
                    has_issue(report, "invalid_docking_target", "/target") &&
                    !has_issue(report, "dock_no_matching_airlock") &&
                    !has_issue(report, "pending_F21"),
                "Invalid target identity is rejected even with all checks disabled");
      }
    }
  });
  suite.run("alignment uses the selected port centre", [&] {
    auto station = blank("station");
    const auto near_port = add_module(station, "dockingPort", 10, 10);
    const auto far_port = add_module(station, "dockingPort", 13, 10);
    fill_rectangle(station, 10, 10, 4, 1);
    // The visitor is one cell from the near port and two from the far port.
    const auto visitor_bytes = ship(11, 10).dump();
    const auto require_alignment_at = [&](std::uint64_t port, bool fits) {
      const auto report = dock(station.dump(), 0, port, visitor_bytes,
                               orthogonal, schema, isolated());
      require(report.at("data").at("target").at("moduleId") == port,
              "The report identifies the requested port");
      outcome(report, fits, 1, 1, 1, 1, fits ? 1 : 0);
    };

    require_alignment_at(near_port, true);
    require_alignment_at(far_port, false);
    auto &modules = station["decks"][0]["modules"];
    std::reverse(modules.begin(), modules.end());
    require_alignment_at(near_port, true);
    require_alignment_at(far_port, false);
  });
  suite.run("all compatible candidates count and any aligned later candidate wins", [&] {
    auto visitor = aligned_visitor();
    add_module(visitor, "airlock", 6, 14, 1); // Exterior, three cells away.
    add_module(visitor, "airlock", 6, 11, 1); // Coincident centres.
    auto &modules = visitor["decks"][0]["modules"];
    std::rotate(modules.begin(), modules.end() - 2, modules.end());
    require(validate(visitor.dump(), orthogonal, schema).at("pass") == true,
            "Every candidate belongs to a genuinely valid real visitor");
    const auto station = orthogonal_station();
    const auto report = dock_at_port(station, visitor, orthogonal, schema);
    auto details = port_policy_details();
    details.update({{"airlockCount", 3}, {"compatibleInterfaceCount", 3},
                    {"exteriorOutwardCount", 3}, {"sameDeckExteriorCount", 3},
                    {"alignedAirlockCount", 2}});
    require(report.at("pass") == true &&
                report.at("data").at("checks").at("c").at("details") ==
                    details,
            "A distant first airlock cannot conceal either later aligned one");
    std::reverse(modules.begin(), modules.end());
    require(dock_at_port(station, visitor, orthogonal, schema) == report,
            "Permutation cannot expose a first-airlock picker");
    require(report.at("data").size() == 3,
            "No invented chosen candidate or docking transform is returned");
  });
  suite.run("interface exterior and absence filters remain independent", [&] {
    auto visitor = ship(10, 10);
    visitor["decks"][0]["modules"][0]["interface"] = "cargo";
    outcome(run(host(), visitor, active, schema), false, 1, 0, 0, 0, 0);
    visitor = ship(10, 10);
    visitor["decks"][0]["floors"]["10,11"] = true;
    outcome(run(host(), visitor, active, schema), false, 1, 1, 0, 0, 0);
    outcome(run(host(), blank(), active, schema), false, 0, 0, 0, 0, 0);
  });
  suite.run(
      "only the loaded airlock kind qualifies as a visitor candidate", [&] {
        // The custom hatch has the same catalogue properties as the stock
        // airlock but a different ID. Conversely, a station port also has
        // docking metadata and a compatible interface, but is not an airlock.
        auto data = orthogonal.data();
        Json hatch;
        for (const auto &part : data.at("parts"))
          if (part.at("id") == "airlock")
            hatch = part;
        require(hatch.is_object(), "The active catalogue contains an airlock");
        hatch["id"] = "testExteriorHatch";
        hatch["name"] = "Test exterior hatch";
        data["parts"].push_back(hatch);
        const auto configured = changed_rules(data, schema);
        const auto station = orthogonal_station();

        auto visitor = aligned_visitor();
        visitor["decks"][0]["modules"][3]["y"] =
            8; // Three cells from the port.
        add_module(visitor, "dockingPort", 6, 11,
                   1); // Coincident, clear exterior.
        require(
            validate(station.dump(), configured, schema).at("pass") == true &&
                validate(visitor.dump(), configured, schema).at("pass") == true,
            "Both designs are valid with a distant airlock and an aligned "
            "port");

        certified_candidate_outcome(
            dock_at_port(station, visitor, configured, schema), false, 1);
        // Replacing only the aligned module's part type makes it a qualifying
        // airlock. Its module ID, position, orientation and interface stay
        // fixed.
        visitor["decks"][0]["modules"].back()["type"] = "testExteriorHatch";
        require(
            validate(visitor.dump(), configured, schema).at("pass") == true,
            "The custom hatch is independently valid under the loaded rules");
        certified_candidate_outcome(
            dock_at_port(station, visitor, configured, schema), true, 2);
      });
  suite.run(
      "carried craft airlocks cannot satisfy their carrier's alignment", [&] {
        const auto imported = import_definition(
            read("fixtures/v3/apsis-kestrel-tender-definition-v3.json"),
            orthogonal, schema);
        require(imported.ok(),
                "The canonical carrier imports under the test rules");
        const auto &carrier = imported.value->definition.at("blueprint");
        const auto &craft =
            carrier.at("decks").at(1).at("modules").at(10).at("craft");
        require(
            validate(carrier.dump(), orthogonal, schema).at("pass") == true &&
                validate(craft.dump(), orthogonal, schema).at("pass") == true,
            "Carrier and carried Skiff both pass structural validation");

        // Generate the same known-good station geometry at two positions. Its
        // bottom-edge target is at (x,y); all other modules translate together.
        const auto station_at = [](int x, int y) {
          auto station = blank("station");
          fill_rectangle(station, x - 4, y - 9, 10, 10);
          add_module(station, "cockpit", x - 3, y - 8);
          add_module(station, "microReactor", x - 1, y - 8);
          add_module(station, "microLifeSupport", x + 1, y - 8);
          add_module(station, "airlock", x - 4, y - 6, 1);
          add_module(station, "dockingPort", x, y);
          return station;
        };
        const auto child_port = station_at(12, 10);
        const auto carrier_port = station_at(9, 9);
        for (const auto *station : {&child_port, &carrier_port})
          require(
              validate(station->dump(), orthogonal, schema).at("pass") == true,
              "Both station placements retain structure and clear approaches");

        // The Skiff's local airlock is (12,10) on deck zero. It can certify
        // when visiting in its own right, but not from inside the Kestrel.
        // The carrier's own airlock is (9,8), and can certify at the other
        // port.
        certified_candidate_outcome(
            dock_at_port(child_port, craft, orthogonal, schema), true, 1);
        certified_candidate_outcome(
            dock_at_port(child_port, carrier, orthogonal, schema), false, 1);
        certified_candidate_outcome(
            dock_at_port(carrier_port, carrier, orthogonal, schema), true, 1);
        certified_candidate_outcome(
            dock_at_port(carrier_port, craft, orthogonal, schema), false, 1);
      });
  suite.run(
      "carried craft warning cannot mask an aligned carrier warning", [&] {
        // The carrier's own airlock and the carried hatch use local module IDs.
        // Give them the same ID and clearance fault, but require ordinary
        // part-level clearance only for the child hatch. The root finding must
        // be supplemental, and must not be deduplicated against the child.
        auto data = orthogonal.data();
        Json relaxed_hatch;
        for (const auto &part : data.at("parts"))
          if (part.at("id") == "airlock")
            relaxed_hatch = part;
        require(relaxed_hatch.is_object(), "The stock hatch exists");
        relaxed_hatch["id"] = "testRelaxedHatch";
        relaxed_hatch["name"] = "Test relaxed hatch";
        relaxed_hatch["clearApproach"] = false;
        data["parts"].push_back(relaxed_hatch);
        data["validation"]["requiredAirlock"]["ship"] = false;
        data["validation"]["checks"]["blocked_approach"]["severity"] =
            "warning";
        const auto configured = changed_rules(data, schema);

        const auto imported = import_definition(
            read("fixtures/v3/apsis-kestrel-tender-definition-v3.json"),
            orthogonal, schema);
        require(imported.ok(), "The canonical carrier imports");
        auto carrier = imported.value->definition.at("blueprint");
        auto &root_deck = carrier["decks"][0];
        auto &root_hatch = root_deck["modules"][7];
        const auto id = root_hatch.at("id").get<std::uint64_t>();
        root_hatch["type"] = "testRelaxedHatch";
        // The root hatch at (9,8) faces left. Connect a spur to (7,8)
        // without filling (8,8), preserving exterior status but blocking
        // the full approach.
        for (const auto *cell : {"8,9", "7,9", "7,8"})
          root_deck["floors"][cell] = true;

        auto &craft = carrier["decks"][1]["modules"][10]["craft"];
        auto &child_hatch = craft["decks"][0]["modules"][5];
        child_hatch["id"] = id;
        craft["nextId"] = id + 1;
        // Rotate the existing child hatch toward its own floor at (12,11).
        // Its footprint and dimensions are unchanged.
        child_hatch["r"] = 0;

        const std::string root_path = "/blueprint/decks/0/modules/7";
        const std::string child_path =
            "/blueprint/decks/1/modules/10/craft/decks/0/modules/5";
        const Json details = {{"deck", 0},
                              {"moduleId", id},
                              {"rule", "/validation/checks/blocked_approach"}};
        const auto standalone = validate(carrier.dump(), configured, schema);
        require(
            standalone.at("pass") == true &&
                !has_issue(standalone, "blocked_approach", root_path) &&
                has_issue(standalone, "blocked_approach", child_path) &&
                !has_issue(standalone, "carried_not_ready"),
            "Only the ordinary child clearance warning appears in validation");

        auto station = blank("station");
        fill_rectangle(station, 5, 0, 10, 10);
        add_module(station, "cockpit", 6, 1);
        add_module(station, "microReactor", 8, 1);
        add_module(station, "microLifeSupport", 10, 1);
        add_module(station, "airlock", 5, 3, 1);
        add_module(station, "dockingPort", 9, 9);
        require(validate(station.dump(), configured, schema).at("pass") == true,
                "The station has clear approaches and accessible systems");

        const auto child =
            std::find_if(standalone.at("issues").begin(),
                         standalone.at("issues").end(), [&](const Json &issue) {
                           return issue.at("code") == "blocked_approach" &&
                                  issue.at("path") == child_path;
                         });
        require(
            child != standalone.at("issues").end() &&
                child->at("severity") == "warning" &&
                child->at("details") == details,
            "The ordinary child warning reports the child's local identity");
        auto expected_child = *child;
        expected_child["path"] = "/visitor" + child_path;

        const auto require_warnings = [&](const Json &report,
                                          bool root_expected) {
          const auto &structural =
              report.at("data").at("checks").at("a").at("details").at(
                  "structuralIssues");
          for (const auto *issues : {&report.at("issues"), &structural}) {
            const auto clearance = [](const Json &item) {
              return item.at("code") == "blocked_approach";
            };
            require(std::count_if(issues->begin(), issues->end(), clearance) ==
                            (root_expected ? 2 : 1) &&
                        std::count(issues->begin(), issues->end(),
                                   expected_child) == 1,
                    "The child warning is preserved unchanged and only once");
            const auto root = std::find_if(
                issues->begin(), issues->end(), [&](const Json &issue) {
                  return clearance(issue) &&
                         issue.at("path") == "/visitor" + root_path;
                });
            require((root != issues->end()) == root_expected,
                    "Only enabled alignment with a qualifying carrier hatch "
                    "supplements its own warning");
            if (root_expected)
              require(
                  root->at("severity") == "warning" &&
                      root->at("details") == details,
                  "The root warning has the same local ID but a distinct path");
          }
        };

        const auto aligned = dock_at_port(station, carrier, configured, schema);
        certified_candidate_outcome(aligned, true, 1);
        require_warnings(aligned, true);

        DockOptions options;
        options.matchingAirlock = false;
        const auto disabled =
            dock_at_port(station, carrier, configured, schema, options);
        require(disabled.at("pass") == true &&
                    disabled.at("data").at("checks").at("a").at("status") ==
                        "PASS" &&
                    disabled.at("data").at("checks").at("c").at("status") ==
                        "DISABLED" &&
                    disabled.at("data").at("checks").at("c").at("details") ==
                        aligned.at("data").at("checks").at("c").at("details"),
                "Disabling matching preserves measured geometry and ordinary "
                "warnings");
        require_warnings(disabled, false);

        const auto distant =
            dock_at_port(orthogonal_station(), carrier, configured, schema);
        certified_candidate_outcome(distant, false, 1);
        require_warnings(distant, false);
      });
  suite.run("target kind, not stock part ID, selects port alignment", [&] {
    auto data = orthogonal.data();
    // Exchange the docking roles of the two stock catalogue IDs. Both
    // footprints stay 1x1 and the replacement hangar fits a complete visitor.
    for (auto &part : data["parts"]) {
      if (part.at("id") == "dockingPort") {
        part["docking"] = {{"kind", "hangar"}, {"interface", "standard"},
                           {"maxWidthM", 24}, {"maxLengthM", 24}, {"maxDecks", 2}};
      } else if (part.at("id") == "stationHangar") {
        part["w"] = 1;
        part["h"] = 1;
        part["docking"] = {{"kind", "port"}, {"interface", "standard"}};
      }
    }
    auto hangar = orthogonal_station(); // Stock port ID, loaded hangar kind.
    auto port = hangar;
    port["decks"][0]["modules"].back()["type"] = "stationHangar";
    for (bool legacy : {false, true}) {
      auto policy = data;
      if (legacy)
        policy["docking"].erase("alignment");
      const auto configured = changed_rules(policy, schema);
      require(validate(port.dump(), configured, schema).at("pass") == true &&
                  validate(hangar.dump(), configured, schema).at("pass") == true,
              "Both rule-defined targets are structurally valid");
      for (int y : {10, 9}) {
        auto visitor = aligned_visitor();
        visitor["decks"][0]["modules"][3]["y"] = y;
        require(validate(visitor.dump(), configured, schema).at("pass") == true,
                "Both one-cell and two-cell visitors retain valid structure");

        const auto certified = dock_at_port(port, visitor, configured, schema);
        certified_candidate_outcome(certified, y == 10, 1);
        require(certified.at("data").at("target").at("kind") == "port",
                "A hangar-named part with port metadata uses the resolved rule");

        const auto pending = dock_at_port(hangar, visitor, configured, schema);
        const auto &result = pending.at("data");
        const auto &checks = result.at("checks");
        const Json counts = {{"airlockCount", 1}, {"compatibleInterfaceCount", 1},
                             {"exteriorOutwardCount", 1}};
        require(pending.at("pass") == false && result.at("pending") == true &&
                    result.at("target").at("kind") == "hangar" &&
                    result.at("hangar").at("widthLengthFit") == true &&
                    result.at("hangar").at("deckCountFits") == true &&
                    checks.at("c").at("enabled") == true &&
                    checks.at("c").at("status") == "PENDING" &&
                    checks.at("c").at("details") == counts &&
                    has_issue(pending, "pending_F21") &&
                    !has_issue(pending, "pending_F19") &&
                    !has_issue(pending, "dock_no_matching_airlock"),
                "A port-named hangar remains pending at either centre distance");
        for (const auto *other : {"a", "b", "d"})
          require(checks.at(other).at("status") == "PASS",
                  "Pending hangar alignment is the only blocking check");

        DockOptions options;
        options.matchingAirlock = false;
        const auto disabled = dock_at_port(hangar, visitor, configured, schema, options);
        const auto &matching = disabled.at("data").at("checks").at("c");
        require(disabled.at("pass") == true &&
                    disabled.at("data").at("pending") == false &&
                    matching.at("enabled") == false &&
                    matching.at("status") == "DISABLED" &&
                    matching.at("details") == counts &&
                    !has_issue(disabled, "pending_F21"),
                "Disabling matching leaves the fitting rule-defined hangar certified");
      }
    }
  });
  suite.run("mixed station targets retain independently selected docking policies", [&] {
    auto data = orthogonal.data();
    for (auto &part : data["parts"]) {
      if (part.at("id") == "stationHangar") {
        part["w"] = 1;
        part["h"] = 1;
        part["docking"]["maxWidthM"] = 24;
        part["docking"]["maxLengthM"] = 24;
      }
    }
    const auto configured = changed_rules(data, schema);
    auto station = orthogonal_station();
    // Port ID 5 is standard, centred at (6.5,11.5). The cargo hangar
    // has a different centre and no settled centre-distance requirement.
    const auto hangar_id = add_module(station, "stationHangar", 8, 11, 0, "cargo");
    require(validate(station.dump(), configured, schema).at("pass") == true,
            "Both targets coexist on a structurally valid station");

    for (const int airlock_y : {10, 9}) {
      for (bool cargo_present : {false, true}) {
        auto visitor = aligned_visitor();
        visitor["decks"][0]["modules"][3]["y"] = airlock_y;
        // The spare's centre is (6.5,13.5), outside both one-cell bounds.
        // Changing its interface does not affect hull or crew access.
        add_module(visitor, "airlock", 6, 13, 1,
                   cargo_present ? "cargo" : "standard");
        require(validate(visitor.dump(), configured, schema).at("pass") == true,
                "Both airlocks remain independently usable");

        const bool port_fits = airlock_y == 10;
        const int standard_count = cargo_present ? 1 : 2;
        const int cargo_count = cargo_present ? 1 : 0;
        auto port_details = port_policy_details();
        port_details.update({{"airlockCount", 2},
                             {"compatibleInterfaceCount", standard_count},
                             {"exteriorOutwardCount", standard_count},
                             {"sameDeckExteriorCount", standard_count},
                             {"alignedAirlockCount", port_fits ? 1 : 0}});
        const Json hangar_details = {{"airlockCount", 2},
                                     {"compatibleInterfaceCount", cargo_count},
                                     {"exteriorOutwardCount", cargo_count}};

        for (bool matching : {true, false}) {
          DockOptions options;
          options.matchingAirlock = matching;
          const auto port_report = dock(station.dump(), 0, 5, visitor.dump(),
                                        configured, schema, options);
          const auto hangar_report = dock(station.dump(), 0, hangar_id,
                                          visitor.dump(), configured, schema, options);
          const auto &port = port_report.at("data");
          const auto &hangar = hangar_report.at("data");
          const auto &port_check = port.at("checks").at("c");
          const auto &hangar_check = hangar.at("checks").at("c");
          require(port.at("target") == Json{{"deck", 0}, {"moduleId", 5},
                                            {"kind", "port"}, {"interface", "standard"}} &&
                      hangar.at("target") == Json{{"deck", 0}, {"moduleId", hangar_id},
                                                 {"kind", "hangar"}, {"interface", "cargo"}},
                  "Each request selects the specified target and its own interface");
          const bool port_pass = !matching || port_fits;
          const bool missing_hangar_airlock = matching && !cargo_present;
          const bool hangar_pending = matching && cargo_present;
          require(port_report.at("pass") == port_pass &&
                      port_report.at("status") == (port_pass ? "PASS" : "FAIL") &&
                      port.at("pending") == false && !port.contains("hangar") &&
                      port_check.at("enabled") == matching &&
                      port_check.at("status") ==
                          (!matching ? "DISABLED" : port_fits ? "PASS" : "FAIL") &&
                      port_check.at("details") == port_details &&
                      has_issue(port_report, "dock_no_matching_airlock") ==
                          (matching && !port_fits) &&
                      !has_issue(port_report, "pending_F21"),
                  "The selected port uses the inclusive axial boundary even beside a hangar");
          require(hangar_report.at("pass") == !matching &&
                      hangar_report.at("status") == (matching ? "FAIL" : "PASS") &&
                      hangar.at("pending") == hangar_pending &&
                      hangar.at("hangar").at("widthLengthFit") == true &&
                      hangar.at("hangar").at("deckCountFits") == true &&
                      hangar_check.at("enabled") == matching &&
                      hangar_check.at("status") ==
                          (!matching ? "DISABLED" : cargo_present ? "PENDING" : "FAIL") &&
                      hangar_check.at("details") == hangar_details &&
                      has_issue(hangar_report, "pending_F21") == hangar_pending &&
                      has_issue(hangar_report, "dock_no_matching_airlock") ==
                          missing_hangar_airlock &&
                      !has_issue(hangar_report, "pending_F19"),
                  "The selected hangar stays pending only for a compatible exterior airlock");
          for (const auto *check : {"a", "b", "d"}) {
            require(port.at("checks").at(check).at("enabled") == true &&
                        port.at("checks").at(check).at("status") == "PASS" &&
                        hangar.at("checks").at(check) == port.at("checks").at(check),
                    "Target selection and matching switch leave other checks passing");
          }
        }
      }
    }
  });
  suite.run("port policy is independent of the supported target-kind list", [&] {
    // targetKinds is a membership list, not an alignment-policy selector.
    // In particular, a hangar-only catalogue still carries the optional
    // port policy, but must not treat that policy as a hangar convention.
    for (const auto &kinds : {Json::array({"hangar", "port"}),
                              Json::array({"port"}),
                              Json::array({"hangar"})}) {
      for (bool legacy : {false, true}) {
        auto data = orthogonal.data();
        data["docking"]["targetKinds"] = kinds;
        if (legacy)
          data["docking"].erase("alignment");
        for (auto &part : data["parts"]) {
          if (part.at("id") == "stationHangar") {
            part["w"] = 1;
            part["h"] = 1;
            part["docking"]["maxWidthM"] = 24;
            part["docking"]["maxLengthM"] = 24;
          }
          // Keep each catalogue entry and footprint available for saved
          // designs, but remove its docking role if that kind is excluded.
          if (part.at("id") == "stationHangar" ||
              part.at("id") == "dockingPort") {
            const auto &kind = part.at("docking").at("kind");
            if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end())
              part.erase("docking");
          }
        }
        const auto configured = changed_rules(data, schema);
        for (const auto *kind : {"port", "hangar"}) {
          const bool port = std::string_view(kind) == "port";
          const bool supported =
              std::find(kinds.begin(), kinds.end(), Json(kind)) != kinds.end();
          auto station = orthogonal_station();
          station["decks"][0]["modules"].back()["type"] =
              port ? "dockingPort" : "stationHangar";
          require(validate(station.dump(), configured, schema).at("pass") == true,
                  "The target-kind restriction does not invalidate the host hull");

          for (int y : {10, 9}) {
            auto visitor = aligned_visitor();
            visitor["decks"][0]["modules"][3]["y"] = y;
            require(validate(visitor.dump(), configured, schema).at("pass") == true,
                    "Both sides of the alignment threshold are structurally valid");
            const auto report = dock_at_port(station, visitor, configured, schema);
            DockOptions options;
            options.matchingAirlock = false;
            const auto disabled =
                dock_at_port(station, visitor, configured, schema, options);
            if (!supported) {
              for (const auto &rejected : {report, disabled})
                require(rejected.at("pass") == false &&
                            rejected.at("data").is_null() &&
                            has_issue(rejected, "invalid_docking_target", "/target") &&
                            !has_issue(rejected, "dock_no_matching_airlock") &&
                            !has_issue(rejected, "pending_F21"),
                        "A removed docking role cannot be restored by alignment or a switch");
              continue;
            }

            const auto &result = report.at("data");
            const auto &checks = result.at("checks");
            const auto &matching = checks.at("c");
            if (port) {
              certified_candidate_outcome(report, y == 10, 1);
            } else {
              const Json counts = {{"airlockCount", 1},
                                   {"compatibleInterfaceCount", 1},
                                   {"exteriorOutwardCount", 1}};
              require(report.at("pass") == false &&
                          result.at("pending") == true &&
                          result.at("hangar").at("widthLengthFit") == true &&
                          result.at("hangar").at("deckCountFits") == true &&
                          matching.at("status") == "PENDING" &&
                          matching.at("details") == counts &&
                          has_issue(report, "pending_F21") &&
                          !has_issue(report, "pending_F19") &&
                          !has_issue(report, "dock_no_matching_airlock"),
                      "A supported hangar stays pending at both centre distances");
            }
            const auto &disabled_result = disabled.at("data");
            const auto &disabled_checks = disabled_result.at("checks");
            require(result.at("target").at("kind") == kind &&
                        disabled.at("pass") == true &&
                        disabled_result.at("pending") == false &&
                        disabled_checks.at("c").at("status") == "DISABLED" &&
                        disabled_checks.at("c").at("details") == matching.at("details") &&
                        !has_issue(disabled, "pending_F21") &&
                        !has_issue(disabled, "dock_no_matching_airlock"),
                    "Matching is the only unresolved or failed check in these fixtures");
            for (const auto *other : {"a", "b", "d"})
              require(checks.at(other).at("status") == "PASS" &&
                          disabled_checks.at(other) == checks.at(other),
                      "Kind-list membership must not affect other enabled F18 checks");
          }
        }
      }
    }
  });
  suite.run("wrong-deck airlock rejects a port but leaves a hangar pending", [&] {
    auto data = orthogonal.data();
    for (auto &part : data["parts"]) {
      if (part.at("id") == "stationHangar") {
        part["w"] = 1;
        part["h"] = 1;
        part["docking"]["maxWidthM"] = 24;
        part["docking"]["maxLengthM"] = 24;
      }
    }
    // Connect a small upper deck to the ordinary station. Its selected
    // target has the same centre as the lower port, but no visitor deck
    // at that array index. Replacing just its part kind leaves the host
    // geometry, crew route, clearance and selected module ID unchanged.
    auto station = orthogonal_station();
    add_module(station, "ladder", 8, 10);
    auto upper = blank();
    upper["nextId"] = station.at("nextId");
    fill_rectangle(upper, 6, 10, 3, 2);
    add_module(upper, "ladder", 8, 10);
    const auto target_id = add_module(upper, "dockingPort", 6, 11);
    station["nextId"] = upper.at("nextId");
    station["decks"].push_back(std::move(upper["decks"][0]));
    auto hangar_station = station;
    hangar_station["decks"][1]["modules"][1]["type"] = "stationHangar";

    for (bool legacy : {false, true}) {
      auto policy = data;
      if (legacy)
        policy["docking"].erase("alignment");
      const auto configured = changed_rules(policy, schema);
      require(validate(station.dump(), configured, schema).at("pass") == true &&
                  validate(hangar_station.dump(), configured, schema).at("pass") ==
                      true,
              "Both upper-deck target variants are independently valid");

      for (int y : {10, 11}) {
        auto visitor = aligned_visitor();
        visitor["decks"][0]["modules"][3]["y"] = y;
        require(validate(visitor.dump(), configured, schema).at("pass") == true,
                "The one-deck visitor has a clear, reachable airlock");
        certified_candidate_outcome(
            dock_at_port(station, visitor, configured, schema), true, 1);

        auto port_counts = port_policy_details();
        port_counts.update({{"airlockCount", 1},
                            {"compatibleInterfaceCount", 1},
                            {"exteriorOutwardCount", 1},
                            {"sameDeckExteriorCount", 0},
                            {"alignedAirlockCount", 0}});
        const Json hangar_counts = {{"airlockCount", 1},
                                   {"compatibleInterfaceCount", 1},
                                   {"exteriorOutwardCount", 1}};

        for (bool matching : {true, false}) {
          DockOptions options;
          options.matchingAirlock = matching;
          const auto port = dock(station.dump(), 1, target_id, visitor.dump(),
                                 configured, schema, options);
          const auto hangar = dock(hangar_station.dump(), 1, target_id,
                                   visitor.dump(), configured, schema, options);
          const auto &port_data = port.at("data");
          const auto &hangar_data = hangar.at("data");
          const auto &port_checks = port_data.at("checks");
          const auto &hangar_checks = hangar_data.at("checks");
          require(port_data.at("target") ==
                      Json{{"deck", 1}, {"moduleId", target_id},
                           {"kind", "port"}, {"interface", "standard"}} &&
                      hangar_data.at("target") ==
                          Json{{"deck", 1}, {"moduleId", target_id},
                               {"kind", "hangar"}, {"interface", "standard"}},
                  "Both calls retain the selected upper-deck target identity");
          require(port.at("pass") == !matching &&
                      port.at("status") == (matching ? "FAIL" : "PASS") &&
                      port_data.at("pending") == false &&
                      !port_data.contains("hangar") &&
                      port_checks.at("c").at("enabled") == matching &&
                      port_checks.at("c").at("status") ==
                          (matching ? "FAIL" : "DISABLED") &&
                      port_checks.at("c").at("details") == port_counts &&
                      has_issue(port, "dock_no_matching_airlock") == matching &&
                      !has_issue(port, "pending_F21"),
                  "Coincident or one-cell centres cannot excuse a port deck mismatch");
          require(hangar.at("pass") == !matching &&
                      hangar.at("status") == (matching ? "FAIL" : "PASS") &&
                      hangar_data.at("pending") == matching &&
                      hangar_data.at("hangar").at("widthLengthFit") == true &&
                      hangar_data.at("hangar").at("deckCountFits") == true &&
                      hangar_checks.at("c").at("enabled") == matching &&
                      hangar_checks.at("c").at("status") ==
                          (matching ? "PENDING" : "DISABLED") &&
                      hangar_checks.at("c").at("details") == hangar_counts &&
                      has_issue(hangar, "pending_F21") == matching &&
                      !has_issue(hangar, "dock_no_matching_airlock") &&
                      !has_issue(hangar, "pending_F19"),
                  "A fitting hangar awaits F21 without enforcing the port deck rule");
          for (const auto *check : {"a", "b", "d"})
            require(port_checks.at(check).at("enabled") == true &&
                        port_checks.at(check).at("status") == "PASS" &&
                        hangar_checks.at(check) == port_checks.at(check),
                    "The deck convention must not modify other docking checks");
        }
      }
    }
  });
  suite.run("each candidate uses its own rotated catalogue footprint", [&] {
    auto data = orthogonal.data();
    dimensions(data, 1, 2, 1, 1);
    Json custom;
    for (const auto &part : data.at("parts"))
      if (part.at("id") == "airlock")
        custom = part;
    require(custom.is_object(), "The catalogue contains the stock hatch");
    custom["id"] = "testVariableHatch";
    custom["name"] = "Variable footprint hatch";
    data["parts"].push_back(custom);

    auto station = orthogonal_station();
    station["decks"][0]["modules"].back()["y"] = 10;
    // The selected 1x2 port is centred at (6.5,11). The standard hatch
    // at (6,10) is 0.5 cells away on the shared column. The custom hatch
    // starts at (6,11), also faces left, and never overlaps the standard
    // hatch or the other systems in the complete visitor.
    for (bool tall : {false, true}) {
      auto configured_data = data;
      // Left-facing rotation swaps these unrotated dimensions:
      // 2x1 -> 1x2, centre (6.5,12): axial, exactly one cell.
      // 1x2 -> 2x1, centre (7,11.5): diagonal, not eligible.
      configured_data["parts"].back()["w"] = tall ? 2 : 1;
      configured_data["parts"].back()["h"] = tall ? 1 : 2;
      const auto configured = changed_rules(configured_data, schema);
      require(validate(station.dump(), configured, schema).at("pass") == true,
              "The rectangular port belongs to a valid station");

      for (bool stock_near : {false, true}) {
        auto visitor = aligned_visitor();
        visitor["decks"][0]["modules"][3]["y"] = stock_near ? 10 : 8;
        add_module(visitor, "testVariableHatch", 6, 11, 1);
        const int aligned = (stock_near ? 1 : 0) + (tall ? 1 : 0);
        const bool fits = aligned != 0;
        auto details = port_policy_details();
        details.update({{"airlockCount", 2}, {"compatibleInterfaceCount", 2},
                        {"exteriorOutwardCount", 2}, {"sameDeckExteriorCount", 2},
                        {"alignedAirlockCount", aligned}});

        for (bool reversed : {false, true}) {
          if (reversed) {
            auto &modules = visitor["decks"][0]["modules"];
            std::reverse(modules.begin(), modules.end());
          }
          require(validate(visitor.dump(), configured, schema).at("pass") == true,
                  "Both differently sized exterior hatches are independently valid");
          const auto report = dock_at_port(station, visitor, configured, schema);
          const auto &result = report.at("data");
          const auto &checks = result.at("checks");
          require(report.at("pass") == fits &&
                      report.at("status") == (fits ? "PASS" : "FAIL") &&
                      result.at("pending") == false &&
                      checks.at("c").at("enabled") == true &&
                      checks.at("c").at("status") == (fits ? "PASS" : "FAIL") &&
                      checks.at("c").at("details") == details &&
                      has_issue(report, "dock_no_matching_airlock") == !fits &&
                      !has_issue(report, "pending_F21"),
                  "The exact candidate count uses each hatch's own rotated centre");
          for (const auto *other : {"a", "b", "d"})
            require(checks.at(other).at("enabled") == true &&
                        checks.at(other).at("status") == "PASS",
                    "Only the alignment result changes with candidate dimensions");
        }
      }
    }
  });
  suite.run("mixed candidates cannot combine their qualifying properties", [&] {
    const auto station = host();
    auto visitor = blank();
    const auto add_airlock = [&](int x, int y, int rotation,
                                 std::string_view interface = "") {
      add_module(visitor, "airlock", x, y, rotation, interface);
      fill_rectangle(visitor, x, y, 1, 1);
    };
    // Each candidate fails a different stage of the alignment check.
    add_airlock(10, 9, 1, "cargo"); // Axial but incompatible.
    add_airlock(10, 10, 0);        // Coincident but faces an adjacent floor.
    fill_rectangle(visitor, 10, 11, 1, 1);
    add_airlock(14, 10, 0);        // Same deck but too far.
    add_airlock(11, 11, 0);        // Same deck but diagonal.
    auto upper = ship(10, 10);
    upper["decks"][0]["modules"][0]["id"] = visitor.at("nextId");
    visitor["nextId"] = visitor.at("nextId").get<std::uint64_t>() + 1;
    visitor["decks"].push_back(std::move(upper["decks"][0]));
    // The upper candidate is coincident, compatible and exterior, but its
    // deck cannot be borrowed from the distant or diagonal candidates.
    const auto rejected = run(station, visitor, orthogonal, schema);
    outcome(rejected, false, 5, 4, 3, 2, 0);

    // An independently definite failure remains blocking when the docking
    // diagnostic is a warning. Disabling (c) retains its measured details.
    auto data = orthogonal.data();
    data["validation"]["checks"]["docking"]["severity"] = "warning";
    const auto warning_rules = changed_rules(data, schema);
    const auto warning = run(station, visitor, warning_rules, schema);
    const auto &matching = warning.at("data").at("checks").at("c");
    require(matching == rejected.at("data").at("checks").at("c") &&
                warning.at("status") == "FAIL" && warning.at("pass") == false &&
                warning.at("data").at("pending") == false,
            "Geometry decides the check independently of diagnostic severity");
    const auto &issues = warning.at("issues");
    const auto found = std::find_if(issues.begin(), issues.end(),
                                    [](const Json &item) {
      return item.at("code") == "dock_no_matching_airlock";
    });
    auto expected = port_policy_details();
    expected.update({{"check", "c"}, {"interface", "standard"}});
    require(found != issues.end() && found->at("severity") == "warning" &&
                found->at("details") == expected &&
                found->at("path") == "/visitor/blueprint/decks" &&
                std::none_of(issues.begin(), issues.end(), [](const Json &item) {
                  return item.at("severity") == "error";
                }) && !has_issue(warning, "pending_F21"),
            "The warning-only geometry failure has the complete policy details");
    auto options = isolated();
    options.matchingAirlock = false;
    const auto disabled = dock(station.dump(), 0, 1, visitor.dump(),
                               warning_rules, schema, options);
    const auto &disabled_check = disabled.at("data").at("checks").at("c");
    require(disabled.at("pass") == true &&
                disabled.at("data").at("pending") == false &&
                disabled_check.at("enabled") == false &&
                disabled_check.at("status") == "DISABLED" &&
                disabled_check.at("details") == matching.at("details") &&
                !has_issue(disabled, "dock_no_matching_airlock") &&
                !has_issue(disabled, "pending_F21"),
            "Disabling matching suppresses the failure, not the measurements");

    add_airlock(9, 10, 1); // A genuinely aligned, exterior standard candidate.
    outcome(run(station, visitor, orthogonal, schema), true, 6, 5, 4, 3, 1);
    auto &modules = visitor["decks"][0]["modules"];
    std::reverse(modules.begin(), modules.end());
    outcome(run(station, visitor, orthogonal, schema), true, 6, 5, 4, 3, 1);
  });
  suite.run("port alignment uses effective interfaces with and without policy", [&] {
    auto data = orthogonal.data();
    // Keep the global default standard, but make both catalog entries cargo.
    // An omitted module interface must use its own part's interface, while an
    // explicit override takes precedence over that catalog entry.
    for (auto &part : data["parts"])
      if (part.at("id") == "dockingPort" || part.at("id") == "airlock")
        part["docking"]["interface"] = "cargo";
    const auto configured = changed_rules(data, schema);
    data["docking"].erase("alignment");
    const auto legacy = changed_rules(data, schema);

    struct Placement {
      const char *port_override;
      const char *airlock_override;
      const char *target_interface;
      int y;
      bool compatible;
      bool aligned;
    };
    // The host centre is (6.5,11.5); y=10 and y=9 give respectively
    // one and two cells of axial separation. Neither moves the airlock
    // off the visitor's clear, reachable left edge.
    constexpr std::array<Placement, 7> placements{{
        {"", "", "cargo", 10, true, true},
        {"", "", "cargo", 9, true, false},
        {"", "standard", "cargo", 10, false, false},
        {"standard", "", "standard", 10, false, false},
        {"standard", "standard", "standard", 10, true, true},
        {"cargo", "cargo", "cargo", 10, true, true},
        {"standard", "standard", "standard", 9, true, false}
    }};
    for (const auto &[port_override, airlock_override, target_interface, y,
                      compatible, aligned] : placements) {
      auto station = orthogonal_station();
      auto visitor = aligned_visitor();
      auto &port = station["decks"][0]["modules"].back();
      auto &airlock = visitor["decks"][0]["modules"][3];
      if (*port_override)
        port["interface"] = port_override;
      if (*airlock_override)
        airlock["interface"] = airlock_override;
      airlock["y"] = y;

      require(validate(station.dump(), configured, schema).at("pass") == true &&
                  validate(visitor.dump(), configured, schema).at("pass") == true,
              "Interface and distance variations keep both designs structurally valid");
      auto expected = port_policy_details();
      expected.update({{"airlockCount", 1},
                       {"compatibleInterfaceCount", compatible ? 1 : 0},
                       {"exteriorOutwardCount", compatible ? 1 : 0},
                       {"sameDeckExteriorCount", compatible ? 1 : 0},
                       {"alignedAirlockCount", aligned ? 1 : 0}});
      auto explicit_report = dock_at_port(station, visitor, configured, schema);
      const auto &result = explicit_report.at("data");
      const auto &checks = result.at("checks");
      require(explicit_report.at("pass") == aligned &&
                  explicit_report.at("status") == (aligned ? "PASS" : "FAIL") &&
                  result.at("pending") == false &&
                  result.at("target").at("interface") == target_interface &&
                  checks.at("c").at("enabled") == true &&
                  checks.at("c").at("status") == (aligned ? "PASS" : "FAIL") &&
                  checks.at("c").at("details") == expected &&
                  !has_issue(explicit_report, "pending_F21"),
              "Matching uses each effective interface before the axial-distance test");
      for (const auto *other : {"a", "b", "d"})
        require(checks.at(other).at("status") == "PASS",
                "Only matching may prevent certification for these placements");

      const auto &issues = explicit_report.at("issues");
      const auto matching_issue = [](const Json &item) {
        return item.at("code") == "dock_no_matching_airlock";
      };
      require(std::count_if(issues.begin(), issues.end(), matching_issue) ==
                  (aligned ? 0 : 1),
              "Exactly one matching diagnostic accompanies a definite failure");
      if (!aligned) {
        const auto found = std::find_if(issues.begin(), issues.end(), matching_issue);
        auto details = port_policy_details();
        details.update({{"check", "c"}, {"interface", target_interface}});
        require(found->at("severity") == "error" &&
                    found->at("path") == "/visitor/blueprint/decks" &&
                    found->at("details") == details,
                "Failure identifies the selected port's effective required interface");
      }

      auto legacy_report = dock_at_port(station, visitor, legacy, schema);
      require(explicit_report.at("rulesSha256") == configured.sha256() &&
                  legacy_report.at("rulesSha256") == legacy.sha256() &&
                  configured.sha256() != legacy.sha256(),
              "The distinct loaded rule snapshots retain their own identities");
      explicit_report.erase("rulesSha256");
      legacy_report.erase("rulesSha256");
      require(explicit_report == legacy_report,
              "Omitting the optional policy preserves the entire docking outcome");
    }
  });
  suite.run("custom interface identifiers match exactly before centre distance", [&] {
    // These are three distinct, declared interfaces, not aliases. All three
    // visitor hatches have clear, reachable exterior approaches. Only the
    // prefix and case variants are within one cell of the selected port.
    auto data = orthogonal.data();
    for (const auto *name : {"Survey_2", "survey_2", "Survey_20"})
      data["docking"]["interfaces"].push_back(name);
    for (auto &part : data["parts"])
      if (part.at("id") == "dockingPort" || part.at("id") == "airlock")
        part["docking"]["interface"] = "Survey_2";
    const auto configured = changed_rules(data, schema);
    auto station = orthogonal_station();
    auto visitor = aligned_visitor();
    visitor["decks"][0]["modules"][3]["interface"] = "survey_2";
    add_module(visitor, "airlock", 6, 11, 1, "Survey_20");
    add_module(visitor, "airlock", 6, 9, 1);

    require(validate(visitor.dump(), configured, schema).at("pass") == true,
            "All three catalogue-defined interfaces are valid visitor geometry");

    struct Target {
      const char *interface;
      bool aligns;
    };
    for (const auto &[interface, aligns] : std::array<Target, 3>{{
             {"Survey_2", false}, {"survey_2", true}, {"Survey_20", true}}}) {
      station["decks"][0]["modules"].back()["interface"] = interface;
      require(validate(station.dump(), configured, schema).at("pass") == true,
              "Each declared interface is valid on the selected host port");

      const auto report = dock_at_port(station, visitor, configured, schema);
      const auto &result = report.at("data");
      const auto &checks = result.at("checks");
      auto details = port_policy_details();
      details.update({{"airlockCount", 3},
                      {"compatibleInterfaceCount", 1},
                      {"exteriorOutwardCount", 1},
                      {"sameDeckExteriorCount", 1},
                      {"alignedAirlockCount", aligns ? 1 : 0}});
      require(report.at("status") == (aligns ? "PASS" : "FAIL") &&
                  report.at("pass") == aligns &&
                  result.at("pending") == false &&
                  result.at("target").at("interface") == interface &&
                  checks.at("c") == Json{{"enabled", true},
                                         {"status", aligns ? "PASS" : "FAIL"},
                                         {"details", details}} &&
                  !has_issue(report, "pending_F21"),
              "Only identical interface tokens contribute to the axial match");
      for (const auto *other : {"a", "b", "d"})
        require(checks.at(other).at("status") == "PASS",
                "Interface selection must not disturb independent checks");

      const auto &issues = report.at("issues");
      const auto match_failure = [](const Json &item) {
        return item.at("code") == "dock_no_matching_airlock";
      };
      require(std::count_if(issues.begin(), issues.end(), match_failure) ==
                  (aligns ? 0 : 1),
              "Only the distant, exactly compatible hatch fails matching");
      if (!aligns) {
        const auto failed = std::find_if(issues.begin(), issues.end(), match_failure);
        auto expected = port_policy_details();
        expected.update({{"check", "c"}, {"interface", interface}});
        require(failed->at("severity") == "error" &&
                    failed->at("path") == "/visitor/blueprint/decks" &&
                    failed->at("details") == expected,
                "The alignment fault preserves the exact custom interface");
      }

      DockOptions options;
      options.matchingAirlock = false;
      const auto disabled =
          dock_at_port(station, visitor, configured, schema, options);
      require(disabled.at("pass") == true &&
                  disabled.at("data").at("pending") == false &&
                  disabled.at("data").at("checks").at("c") ==
                      Json{{"enabled", false},
                           {"status", "DISABLED"},
                           {"details", details}} &&
                  !has_issue(disabled, "dock_no_matching_airlock"),
              "Disabling the check retains exact counts for custom interfaces");
    }
  });
  suite.run("saved docking geometry is recalculated under active rules", [&] {
    const auto station = orthogonal_station();
    const auto visitor = aligned_visitor();
    const auto footprint_rules = [&](int port_width, int airlock_width) {
      auto data = orthogonal.data();
      // The port faces down (r=0); the airlock faces left (r=1), so
      // its effective horizontal span comes from the catalogue height.
      dimensions(data, port_width, 1, 1, airlock_width);
      return changed_rules(data, schema);
    };
    const auto narrow = footprint_rules(1, 1);
    const auto mixed = footprint_rules(1, 2);
    const auto saved_definition = [&](const Json &blueprint,
                                      const RulesSnapshot &saved_rules) {
      const auto imported =
          import_definition(blueprint.dump(), saved_rules, schema);
      require(imported.ok(), "The saved v4 definition must be schema-valid");
      return imported.value->definition;
    };

    // Identical blueprint origins, deck indices and facings throughout:
    // the port is at (6,11) and the airlock at (6,10), both with height 1.
    // Equal horizontal spans make the centres a full cell apart on one
    // axis. Unequal spans add a half-cell offset on the other axis.
    for (int port_width : {1, 2}) {
      for (int airlock_width : {1, 2}) {
        const bool fits = port_width == airlock_width;
        const auto current = footprint_rules(port_width, airlock_width);
        require(validate(station.dump(), current, schema).at("pass") == true &&
                    validate(visitor.dump(), current, schema).at("pass") ==
                        true,
                "Both footprints retain hull support, access and clearance");
        const auto expected = dock_at_port(station, visitor, current, schema);
        certified_candidate_outcome(expected, fits, 1);

        // Save under a snapshot with the opposite alignment result. Both
        // the old rules identity and the historical caches disagree with
        // deciding alignment under the current snapshot.
        const auto &saved_rules = fits ? mixed : narrow;
        certified_candidate_outcome(
            dock_at_port(station, visitor, saved_rules, schema), !fits, 1);
        auto saved_host = saved_definition(station, saved_rules);
        auto saved_visitor = saved_definition(visitor, saved_rules);
        require(saved_host.at("rulesSha256") == saved_rules.sha256() &&
                    saved_visitor.at("rulesSha256") == saved_rules.sha256() &&
                    saved_rules.sha256() != current.sha256(),
                "The wrappers really carry different, older rule identities");

        saved_host["validation"]["ready"] = !fits;
        saved_visitor["validation"]["ready"] = !fits;
        saved_host["derived"]["dockingTargets"] = Json::array();
        saved_visitor["derived"]["airlocks"] = Json::array();
        if (!fits) {
          // A stale cache claims a compatible exterior airlock exactly
          // at the selected port's origin, rather than the actual deck
          // module one row above it.
          saved_host["derived"]["dockingTargets"].push_back(
              {{"id", 5},
               {"deck", 0},
               {"interface", "standard"},
               {"x", 6},
               {"y", 11},
               {"approachClear", true},
               {"reachable", true}});
          saved_visitor["derived"]["airlocks"].push_back(
              {{"id", 4},
               {"deck", 0},
               {"interface", "standard"},
               {"x", 6},
               {"y", 11},
               {"r", 1},
               {"reachable", true},
               {"clear", true}});
        }

        // Exercise each stale input independently as well as both together.
        // Neither side's stored catalogue or cache is an authority.
        for (const auto &[host_input, visitor_input] :
             std::array<std::pair<const Json *, const Json *>, 3>{
                 {{&saved_host, &visitor},
                  {&station, &saved_visitor},
                  {&saved_host, &saved_visitor}}}) {
          const auto report =
              dock_at_port(*host_input, *visitor_input, current, schema);
          certified_candidate_outcome(report, fits, 1);
          require(report == expected &&
                      report.at("rulesSha256") == current.sha256(),
                  "Saved rule identities and caches cannot change any docking "
                  "result");
        }
      }
    }
  });
  suite.run("direct v3 docking inputs use the active port centre policy", [&] {
    const auto historical_host = Json::parse(
        read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json"));
    const auto historical_ship = Json::parse(
        read("fixtures/v3/apsis-skiff-definition-v3.json"));
    auto visitor_blueprint = historical_ship.at("blueprint");
    // A v3 bare blueprint can omit buildType; migration must still identify
    // it as a ship and preserve the Skiff's exterior hatch at (12,10).
    visitor_blueprint.erase("buildType");
    const auto migrated_ship =
        import_definition(historical_ship.dump(), orthogonal, schema);
    require(migrated_ship.ok(), "The original v3 Skiff migrates under active rules");

    // The historical station's catalogue has a 2x2 dockingPort; our active
    // rules use a 1x1 port. Keep the historical wrapper's original rules and
    // caches but give it known-good station geometry on the Skiff's deck.
    // Using the embedded catalogue would reject even the positive controls
    // because both centre coordinates would have different parity.
    struct Placement {
      int x;
      int y;
      bool fits;
    };
    constexpr std::array<Placement, 4> placements{{
        {12, 10, true}, {12, 11, true}, {12, 12, false}, {13, 11, false}}};
    for (const auto &[x, y, fits] : placements) {
      auto station = blank("station");
      fill_rectangle(station, x - 4, y - 9, 10, 10);
      add_module(station, "cockpit", x - 3, y - 8);
      add_module(station, "microReactor", x - 1, y - 8);
      add_module(station, "microLifeSupport", x + 1, y - 8);
      add_module(station, "airlock", x - 4, y - 6, 1);
      add_module(station, "dockingPort", x, y);
      station["schema"] = "apsis-shipyard-v3";
      auto wrapped_host = historical_host;
      wrapped_host["blueprint"] = station;
      const auto migrated_host =
          import_definition(wrapped_host.dump(), orthogonal, schema);
      require(migrated_host.ok(), "The historical wrapper migrates under active rules");
      const auto baseline = dock_at_port(migrated_host.value->definition,
                                         migrated_ship.value->definition,
                                         orthogonal, schema);
      certified_candidate_outcome(baseline, fits, 1);

      // Exercise each raw v3 input form on both sides; the migrated v4
      // control and every direct import must agree on the complete checks.
      for (const auto *host_input : {&station, &wrapped_host}) {
        for (const auto *ship_input :
             std::array<const Json *, 2>{&visitor_blueprint, &historical_ship}) {
          const auto report =
              dock_at_port(*host_input, *ship_input, orthogonal, schema);
          certified_candidate_outcome(report, fits, 1);
          require(report.at("data") == baseline.at("data") &&
                      report.at("rulesSha256") == orthogonal.sha256(),
                  "Direct v3 exports use active geometry, not historical caches or rules");

          DockOptions options;
          options.matchingAirlock = false;
          const auto disabled = dock_at_port(*host_input, *ship_input,
                                             orthogonal, schema, options);
          auto expected = baseline.at("data");
          expected["checks"]["c"]["enabled"] = false;
          expected["checks"]["c"]["status"] = "DISABLED";
          require(disabled.at("pass") == true &&
                      disabled.at("status") == "PASS" &&
                      disabled.at("data") == expected &&
                      !has_issue(disabled, "dock_no_matching_airlock") &&
                      !has_issue(disabled, "pending_F21"),
                  "Migration must preserve independent matching switch behavior");
        }
      }
    }
  });
  suite.run("disabled c suppresses only its own decision and finding", [&] {
    auto options = isolated();
    options.matchingAirlock = false;
    const auto report = dock(host().dump(), 0, 1, ship(0, 0).dump(), active,
                             schema, options);
    require(report.at("pass") == true &&
                report.at("data").at("checks").at("c").at("status") == "DISABLED" &&
                !has_issue(report, "dock_no_matching_airlock") &&
                !has_issue(report, "pending_F21"),
            "The public independent option retains its exact disabled contract");
  });
  suite.run("shipped v4 rules declare the exact port-only alignment policy", [&] {
    const Json expected = {{"targetKind", "port"},
                           {"sameDeck", true},
                           {"singleAxis", true},
                           {"referencePoint", "centres"},
                           {"distanceMetric", "manhattan"},
                           {"maxDistanceCells", 1}};
    require(active.data().at("docking").at("alignment") == expected,
            "The loaded port policy requires a shared deck and one axis");
  });
  suite.run("omitting the whole port policy preserves geometry and diagnostics", [&] {
    auto data = orthogonal.data();
    data["docking"].erase("alignment");
    const auto legacy = changed_rules(data, schema);
    const auto station = host();
    outcome(run(station, ship(10, 10), legacy, schema), true);
    outcome(run(station, ship(11, 10), legacy, schema), true);
    outcome(run(station, ship(12, 10), legacy, schema), false, 1, 1, 1, 1, 0);
    outcome(run(station, ship(11, 11), legacy, schema), false, 1, 1, 1, 1, 0);
    dimensions(data, 2, 2, 1, 1);
    const auto legacy_stock = changed_rules(data, schema);
    outcome(run(station, ship(10, 10), legacy_stock, schema),
            false, 1, 1, 1, 1, 0);
  });
  suite.run("integral JSON representations preserve the exact port boundary",
            [&] {
    auto data = orthogonal.data();
    data["docking"]["alignment"]["maxDistanceCells"] = 1.0;
    for (auto &part : data["parts"]) {
      if (part.at("id") == "dockingPort" || part.at("id") == "airlock") {
        part["w"] = 1.0;
        part["h"] = 1.0;
      }
    }
    const auto decimal_rules = changed_rules(data, schema);

    // JSON integer fields accept mathematical integers, even when their
    // serialized representation has a decimal point. Keep complete valid
    // hulls and vary the selected port and airlock fields only.
    auto station = orthogonal_station();
    auto &port = station["decks"][0]["modules"].back();
    port["x"] = 6.0;
    port["y"] = 11.0;
    port["r"] = 0.0;
    require(validate(station.dump(), decimal_rules, schema).at("pass") == true,
            "Integral decimal port coordinates preserve a valid host");

    for (int y : {9, 10, 11, 12, 13}) {
      auto visitor = aligned_visitor();
      visitor["decks"][0]["modules"][3]["y"] = y;
      const auto integer_report = dock_at_port(
          orthogonal_station(), visitor, orthogonal, schema);
      auto &hatch = visitor["decks"][0]["modules"][3];
      hatch["x"] = 6.0;
      hatch["y"] = static_cast<double>(y);
      hatch["r"] = 1.0;
      require(validate(visitor.dump(), decimal_rules, schema).at("pass") == true,
              "Integral decimal airlock coordinates preserve valid structure");
      const auto decimal_report =
          dock_at_port(station, visitor, decimal_rules, schema);
      certified_candidate_outcome(decimal_report, y >= 10 && y <= 12, 1);
      require(decimal_report.at("data") == integer_report.at("data") &&
                  decimal_report.at("issues") == integer_report.at("issues"),
              "Integral input notation changes neither measured alignment nor diagnostics");
    }

    // Fractional module positions are not admissible, even if rounding
    // would yield a qualifying one-cell or coincident placement. Turning off
    // every docking check cannot bypass schema validation.
    for (double y : {9.9999999, 10.0000001, 11.0000001}) {
      auto visitor = aligned_visitor();
      visitor["decks"][0]["modules"][3]["y"] = y;
      auto options = isolated();
      options.matchingAirlock = false;
      const auto rejected =
          dock_at_port(station, visitor, decimal_rules, schema, options);
      require(rejected.at("pass") == false &&
                  rejected.at("status") == "FAIL" &&
                  rejected.at("data").is_null() &&
                  has_issue(rejected, "schema_error", "/visitor/decks/0/modules/3/y") &&
                  !has_issue(rejected, "dock_no_matching_airlock") &&
                  !has_issue(rejected, "pending_F21"),
              "Near-integral geometry fails import before alignment checks");
    }
  });
  suite.run("schema rejects exceptions to the approved port policy", [&] {
    const std::array<std::pair<const char *, Json>, 16> invalid{{
        {"targetKind", "hangar"}, {"sameDeck", false}, {"singleAxis", false},
        {"referencePoint", "origins"}, {"distanceMetric", "euclidean"},
        {"maxDistanceCells", -1}, {"maxDistanceCells", 0},
        {"maxDistanceCells", 0.5}, {"maxDistanceCells", 2},
        {"maxDistanceCells", 1e100}, {"maxDistanceCells", 0.9999999},
        {"maxDistanceCells", 1.0000001}, {"maxDistanceCells", true},
        {"maxDistanceCells", "1"}, {"sameDeck", 1}, {"singleAxis", "true"}}};
    for (const auto &[key, value] : invalid) {
      auto data = active.data();
      data["docking"]["alignment"][key] = value;
      const auto loaded = load_rules(data.dump(), schema);
      require(!loaded.ok() &&
                  issue(loaded.issues, "schema_error", "/docking/alignment/" + std::string(key)),
              "Rejected port policy value for " + std::string(key) + ": " + value.dump());
    }
    for (const auto *key : {"targetKind", "sameDeck", "singleAxis", "referencePoint",
                            "distanceMetric", "maxDistanceCells"}) {
      auto data = active.data();
      data["docking"]["alignment"].erase(key);
      const auto loaded = load_rules(data.dump(), schema);
      require(!loaded.ok() &&
                  issue(loaded.issues, "schema_error", "/docking/alignment/" + std::string(key)),
              "A present port policy must specify " + std::string(key));
    }
  });
  suite.run("present port policy must be a closed object", [&] {
    for (const auto &invalid : {Json(nullptr), Json::array(), Json("port")}) {
      auto data = active.data();
      data["docking"]["alignment"] = invalid;
      const auto loaded = load_rules(data.dump(), schema);
      require(!loaded.ok() &&
                  issue(loaded.issues, "schema_error", "/docking/alignment"),
              "A malformed alignment policy must not be treated as omitted");
    }
    auto data = active.data();
    data["docking"]["alignment"]["allowDiagonal"] = false;
    const auto loaded = load_rules(data.dump(), schema);
    require(!loaded.ok() &&
                issue(loaded.issues, "schema_error", "/docking/alignment/allowDiagonal"),
            "A present alignment policy must contain exactly the approved fields");
  });
  suite.run("nonsquare cardinal footprints use active directions not rotation index", [&] {
    auto data = active.data();
    dimensions(data, 2, 4, 2, 3);
    for (bool reordered : {false, true}) {
      if (reordered) {
        const auto before = data.at("rotations");
        data["rotations"] = Json::array({before[0], before[2], before[1], before[3]});
      }
      const auto configured = changed_rules(data, schema);
      for (int target = 0; target < 4; ++target)
        for (int air = 0; air < 4; ++air) {
          // Vertical centres (11,12)/(11,11.5), horizontal centres
          // (12,11)/(11.5,11). Matching directions are half a cell apart
          // on one axis. Differing directions are offset on both axes.
          const bool fits = reordered ? (target < 2) == (air < 2)
                                       : (target % 2) == (air % 2);
          outcome(run(host(target), ship(10, 10, air), configured, schema),
                  fits, 1, 1, 1, 1, fits ? 1 : 0);
        }
    }
  });
  suite.run("offset origins align by rotated centres, not footprint edges", [&] {
    auto data = active.data();
    dimensions(data, 6, 8, 2, 4);
    const auto configured = changed_rules(data, schema);

    auto station = blank("station");
    add_module(station, "dockingPort", 8, 8, 1);
    fill_rectangle(station, 8, 8, 8, 6);
    // The rotated port centre is (12,11). The rotated airlock is 4x2,
    // so its coincident origin is (10,10), two cells away on both axes.
    // Include an unrotated 2x4 airlock too, with coincident origin (11,9).
    struct Placement {
      int x;
      int y;
      int rotation;
      int width;
      int height;
      bool fits;
    };
    constexpr std::array<Placement, 12> placements{{
        {10, 10, 1, 4, 2, true},  // coincident centres, unequal origins
        {9, 10, 1, 4, 2, true},   // one cell left
        {11, 10, 1, 4, 2, true},  // one cell right
        {10, 9, 1, 4, 2, true},   // one cell up
        {10, 11, 1, 4, 2, true},  // one cell down
        {8, 10, 1, 4, 2, false},  // two cells left
        {10, 12, 1, 4, 2, false}, // two cells down
        {11, 9, 1, 4, 2, false},  // diagonal
        {8, 8, 1, 4, 2, false},   // same origin, different centres
        {11, 9, 0, 2, 4, true},   // coincident after different rotations
        {11, 10, 0, 2, 4, true},  // one cell down
        {12, 10, 0, 2, 4, false}  // diagonal
    }};
    for (const auto &[x, y, rotation, width, height, fits] : placements) {
      auto visitor = blank();
      add_module(visitor, "airlock", x, y, rotation);
      fill_rectangle(visitor, x, y, width, height);
      outcome(run(station, visitor, configured, schema),
              fits, 1, 1, 1, 1, fits ? 1 : 0);
    }
  });
  suite.run("a floor at either end of a rotated outward face excludes the airlock", [&] {
    auto data = active.data();
    dimensions(data, 2, 1, 2, 1);
    const auto configured = changed_rules(data, schema);
    const auto station = host(1);
    auto visitor = ship(10, 10, 1);
    fill_rectangle(visitor, 10, 11, 1, 1);
    fill_rectangle(visitor, 8, 12, 3, 1);

    // The 1x2 rotated airlock faces left. Floor two columns to its left
    // affects approach, while check (c) inspects the adjacent face at x=9.
    auto distant_floor = visitor;
    fill_rectangle(distant_floor, 8, 11, 1, 1);
    outcome(run(station, distant_floor, configured, schema), true);

    for (int y : {10, 11}) {
      auto adjacent_floor = visitor;
      fill_rectangle(adjacent_floor, 9, y, 1, 1);
      outcome(run(station, adjacent_floor, configured, schema),
              false, 1, 1, 0, 0, 0);
    }
  });
  suite.run("partial hatch support and outward-face occupancy are independent", [&] {
    auto rule_data = orthogonal.data();
    dimensions(rule_data, 1, 1, 2, 1);
    const auto station = orthogonal_station();
    // The 2x1 catalogue hatch rotates to 1x2 at (6,10). Its centre
    // (6.5,11) is half a cell from the port centre (6.5,11.5).
    // A second, usable hatch is well outside the alignment bound.
    auto baseline = aligned_visitor();
    add_module(baseline, "airlock", 6, 14, 1);
    for (const std::string severity : {"error", "warning"}) {
      rule_data["validation"]["checks"]["invalid_blueprint"]["severity"] =
          severity;
      const auto configured = changed_rules(rule_data, schema);
      require(validate(station.dump(), configured, schema).at("pass") == true &&
                  validate(baseline.dump(), configured, schema).at("pass") == true,
              "The supported rotated hatch and its distant spare are valid");
      for (bool supported : {true, false}) {
        for (bool exterior : {true, false}) {
          auto visitor = baseline;
          auto &floors = visitor["decks"][0]["floors"];
          if (!supported)
            floors.erase("6,11"); // A footprint cell, not an outward-face cell.
          if (!exterior)
            floors["5,10"] = true; // Adjacent to the still-supported half.

          const auto standalone = validate(visitor.dump(), configured, schema);
          const bool ordinary_failure =
              (!supported && severity == "error") || !exterior;
          require(standalone.at("pass") == !ordinary_failure,
                  "Only the requested footprint or approach faults block validation");
          Json expected = Json::array();
          for (const auto &item : standalone.at("issues")) {
            if (item.at("code") != "missing_floor" &&
                item.at("code") != "blocked_approach")
              continue;
            const bool support_issue = item.at("code") == "missing_floor";
            require((support_issue ? !supported : !exterior) &&
                        item.at("path") == "/blueprint/decks/0/modules/3" &&
                        item.at("severity") == (support_issue ? severity : "error") &&
                        item.at("details") ==
                            Json{{"deck", 0}, {"moduleId", 4},
                                 {"rule", support_issue
                                              ? "/validation/checks/invalid_blueprint"
                                              : "/validation/checks/blocked_approach"}},
                    "Ordinary findings identify the rotated hatch and active rule");
            auto prefixed = item;
            prefixed["path"] = "/visitor" + item.at("path").get<std::string>();
            expected.push_back(std::move(prefixed));
          }
          require(expected.size() == static_cast<std::size_t>(!supported) +
                                         static_cast<std::size_t>(!exterior),
                  "Exactly the independently introduced ordinary faults are present");
          auto details = port_policy_details();
          details.update({{"airlockCount", 2}, {"compatibleInterfaceCount", 2},
                          {"exteriorOutwardCount", exterior ? 2 : 1},
                          {"sameDeckExteriorCount", exterior ? 2 : 1},
                          {"alignedAirlockCount", exterior ? 1 : 0}});
          for (bool structural : {true, false}) {
            for (bool matching : {true, false}) {
              DockOptions options;
              options.structural = structural;
              options.matchingAirlock = matching;
              const auto report = dock_at_port(station, visitor, configured,
                                               schema, options);
              const auto &data = report.at("data");
              const auto &checks = data.at("checks");
              const bool pass = !(structural && ordinary_failure) &&
                                !(matching && !exterior);
              require(report.at("pass") == pass &&
                          report.at("status") == (pass ? "PASS" : "FAIL") &&
                          data.at("pending") == false &&
                          checks.at("a").at("status") ==
                              (!structural ? "DISABLED" : ordinary_failure ? "FAIL" : "PASS") &&
                          checks.at("c").at("status") ==
                              (!matching ? "DISABLED" : exterior ? "PASS" : "FAIL") &&
                          checks.at("c").at("details") == details &&
                          checks.at("b").at("status") == "PASS" &&
                          checks.at("d").at("status") == "PASS" &&
                          has_issue(report, "dock_no_matching_airlock") ==
                              (matching && !exterior) &&
                          !has_issue(report, "pending_F21"),
                      "Centre alignment is independent of hull support but requires an exterior face");
              const auto faults = [](const Json &issues) {
                Json result = Json::array();
                for (const auto &item : issues)
                  if (item.at("code") == "missing_floor" ||
                      item.at("code") == "blocked_approach")
                    result.push_back(item);
                return result;
              };
              require(faults(checks.at("a").at("details").at("structuralIssues")) == expected &&
                          faults(report.at("issues")) ==
                              (structural ? expected : Json::array()),
                      "Ordinary support and clearance findings are retained exactly, without supplements");
            }
          }
        }
      }
    }
  });
  suite.run(
      "grid corners certify independent outward headings and axial bounds",
      [&] {
        const int width = orthogonal.data().at("grid").at("w").get<int>();
        const int height = orthogonal.data().at("grid").at("h").get<int>();
        constexpr int hull = 10;
        for (bool right : {false, true}) {
          for (bool bottom : {false, true}) {
            const int left = right ? width - hull : 0;
            const int top = bottom ? height - hull : 0;
            const int x = right ? width - 1 : 0;
            const int y = bottom ? height - 1 : 0;
            const int horizontal = right ? 3 : 1;
            const int vertical = bottom ? 0 : 2;

            const auto body = [&](std::string_view kind) {
              auto design = blank(kind);
              fill_rectangle(design, left, top, hull, hull);
              add_module(design, "cockpit", left + 1, top + 1);
              add_module(design, "microReactor", left + 3, top + 1);
              add_module(design, "microLifeSupport", left + 5, top + 1);
              return design;
            };

            // At a corner, each design can independently face either adjoining
            // exterior side. The alignment convention is about centres, not
            // equal or opposing headings. Neither outward face wraps the grid.
            for (bool horizontal_airlock : {false, true}) {
              auto station = body("station");
              add_module(station, "airlock", left, top + 4, 1);
              add_module(station, "dockingPort", x, y,
                         horizontal_airlock ? vertical : horizontal);
              require(validate(station.dump(), orthogonal, schema).at("pass") ==
                          true,
                      "The corner port and independent station airlock are "
                      "structurally valid");

              for (int distance : {0, 1, 2}) {
                auto visitor = body("ship");
                // Slide along the facing edge, without changing the outward
                // direction or moving any other part of the hull.
                const int air_x =
                    x +
                    (horizontal_airlock ? 0 : (right ? -distance : distance));
                const int air_y =
                    y +
                    (horizontal_airlock ? (bottom ? -distance : distance) : 0);
                add_module(visitor, "airlock", air_x, air_y,
                           horizontal_airlock ? horizontal : vertical);
                add_module(visitor, "microEngine", left + 4, top + 8);
                require(
                    validate(visitor.dump(), orthogonal, schema).at("pass") ==
                        true,
                    "Every edge placement retains independent visitor "
                    "structure and clearance");
                certified_candidate_outcome(
                    dock_at_port(station, visitor, orthogonal, schema),
                    distance <= 1, 1);
              }
            }
          }
        }
      });
  suite.run("rotated out-of-grid hatch remains a structural fault", [&] {
    auto data = orthogonal.data();
    dimensions(data, 1, 1, 1, 3);
    const auto configured = changed_rules(data, schema);
    const int right = data.at("grid").at("w").get<int>() - 1;
    const int left = right - 9;

    const auto body = [&](std::string_view kind) {
      auto design = blank(kind);
      fill_rectangle(design, left, 2, 10, 10);
      add_module(design, "cockpit", left + 1, 3);
      add_module(design, "microReactor", left + 3, 3);
      add_module(design, "microLifeSupport", left + 5, 3);
      return design;
    };
    auto station = body("station");
    add_module(station, "airlock", left, 5, 1);
    add_module(station, "dockingPort", right, 7, 3);
    require(validate(station.dump(), configured, schema).at("pass") == true,
            "The one-cell port is valid at the right grid edge");

    struct Placement {
      int offset;
      int y;
      bool aligned;
      bool supported;
    };
    // The right-facing 3x1 visitor footprint ends at the grid edge in
    // the first row. Sliding it right gives coincident centres, then
    // exactly one cell of separation, despite its unsupported overhang.
    // All four module origins are legal input coordinates.
    constexpr std::array<Placement, 4> placements{{
        {-2, 7, true, true},
        {-1, 7, true, false},
        {0, 7, true, false},
        {0, 8, false, false},
    }};
    constexpr std::string_view path = "/blueprint/decks/0/modules/3";
    const std::string dock_path = "/visitor" + std::string(path);

    for (const auto &placement : placements) {
      auto visitor = body("ship");
      const auto hatch_id = add_module(visitor, "airlock",
                                       right + placement.offset, placement.y, 3);
      add_module(visitor, "microEngine", left + 7, 10);
      const auto standalone = validate(visitor.dump(), configured, schema);
      require(standalone.at("pass") == placement.supported &&
                  standalone.at("data").is_object(),
              "Only footprints contained in the grid have valid structure");
      Json expected_findings = Json::array();
      for (const auto *code : {"module_out_of_bounds", "missing_floor"}) {
        const auto &issues = standalone.at("issues");
        const auto found = std::find_if(issues.begin(), issues.end(),
                                       [&](const Json &item) {
          return item.at("code") == code && item.at("path") == path;
        });
        require((found == issues.end()) == placement.supported,
                "The standalone validator identifies both overhang faults");
        if (found != issues.end()) {
          const Json details = {{"deck", 0}, {"moduleId", hatch_id},
                                {"rule", "/validation/checks/invalid_blueprint"}};
          require(found->at("severity") == "error" &&
                      found->at("details") == details,
                  "Both errors retain the ordinary structural severity and identity");
          auto prefixed = *found;
          prefixed["path"] = dock_path;
          expected_findings.push_back(std::move(prefixed));
        }
      }

      auto expected_counts = port_policy_details();
      expected_counts.update({{"airlockCount", 1},
                              {"compatibleInterfaceCount", 1},
                              {"exteriorOutwardCount", 1},
                              {"sameDeckExteriorCount", 1},
                              {"alignedAirlockCount", placement.aligned ? 1 : 0}});
      for (bool structural : {false, true}) {
        for (bool matching : {false, true}) {
          DockOptions options;
          options.structural = structural;
          options.matchingAirlock = matching;
          const auto report =
              dock_at_port(station, visitor, configured, schema, options);
          const auto &result = report.at("data");
          const auto &checks = result.at("checks");
          const bool pass = (!structural || placement.supported) &&
                            (!matching || placement.aligned);
          require(report.at("pass") == pass &&
                      report.at("status") == (pass ? "PASS" : "FAIL") &&
                      result.at("pending") == false &&
                      checks.at("a").at("status") ==
                          (!structural ? "DISABLED"
                                       : placement.supported ? "PASS" : "FAIL") &&
                      checks.at("b").at("status") == "PASS" &&
                      checks.at("d").at("status") == "PASS" &&
                      checks.at("c").at("status") ==
                          (!matching ? "DISABLED"
                                     : placement.aligned ? "PASS" : "FAIL") &&
                      checks.at("c").at("details") == expected_counts &&
                      has_issue(report, "dock_no_matching_airlock") ==
                          (matching && !placement.aligned) &&
                      !has_issue(report, "pending_F21"),
                  "Structural support and exact alignment stay independent");
          const auto &nested =
              checks.at("a").at("details").at("structuralIssues");
          for (const auto &finding : expected_findings) {
            require(std::count(nested.begin(), nested.end(), finding) == 1 &&
                        std::count(report.at("issues").begin(),
                                   report.at("issues").end(), finding) ==
                            (structural ? 1 : 0),
                    "Matching never removes or duplicates an ordinary grid fault");
          }
          for (const auto *code : {"module_out_of_bounds", "missing_floor"})
            require(has_issue(report, code, dock_path) ==
                        (structural && !placement.supported),
                    "Only the structural switch controls public grid errors");
        }
      }
    }
  });
  suite.run("complete rectangular port and airlock certify independent headings", [&] {
    auto data = active.data();
    dimensions(data, 4, 2, 2, 4);
    const auto configured = changed_rules(data, schema);
    constexpr int hull = 12;

    // Build each hull around its own hatch centre. The port and airlock
    // have unequal unrotated dimensions, but both have even sides; their
    // centres can coincide regardless of their independent orientations.
    const auto body = [&](bool station, int cx, int cy, int rotation) {
      const int w = station ? 4 : 2;
      const int h = station ? 2 : 4;
      const bool horizontal = rotation % 2 != 0;
      const int half_w = (horizontal ? h : w) / 2;
      const int half_h = (horizontal ? w : h) / 2;
      const int x = cx - half_w;
      const int y = cy - half_h;
      const int left = rotation == 1 ? x : rotation == 3 ? cx + half_w - hull
                                                         : cx - hull / 2;
      const int top = rotation == 2 ? y : rotation == 0 ? cy + half_h - hull
                                                        : cy - hull / 2;
      auto design = blank(station ? "station" : "ship");
      fill_rectangle(design, left, top, hull, hull);
      add_module(design, "cockpit", left + 4, top + 5);
      add_module(design, "microReactor", left + 5, top + 5);
      add_module(design, "microLifeSupport", left + 6, top + 5);

      // Place the station's required hatch or the visitor's engine on the
      // opposite exterior edge, away from the selected docking module.
      const int opposite = (rotation + 2) % 4;
      const int auxiliary_depth = station ? 4 : 2;
      const int auxiliary_x = opposite == 1 ? left : opposite == 3 ? left + hull - auxiliary_depth
                                                                   : left + 1;
      const int auxiliary_y = opposite == 2 ? top : opposite == 0 ? top + hull - auxiliary_depth
                                                                  : top + 1;
      add_module(design, station ? "airlock" : "microEngine", auxiliary_x,
                 auxiliary_y, opposite);
      add_module(design, station ? "dockingPort" : "airlock", x, y, rotation);
      return design;
    };

    struct Placement {
      int dx;
      int dy;
      bool fits;
    };
    constexpr std::array<Placement, 4> placements{{
        {0, 0, true}, {1, 0, true}, {0, -2, false}, {1, 1, false},
    }};
    for (int heading = 0; heading < 4; ++heading) {
      const auto station = body(true, 13, 12, heading);
      require(validate(station.dump(), configured, schema).at("pass") == true,
              "Every rectangular port orientation has valid structure, access and clearance");
      for (int turn : {1, 2}) {
        // Exercise perpendicular and opposing outward faces, not merely
        // equal rotation indices or equal footprint origins.
        const int visitor_heading = (heading + turn) % 4;
        for (const auto &[dx, dy, fits] : placements) {
          const auto visitor = body(false, 13 + dx, 12 + dy, visitor_heading);
          require(validate(visitor.dump(), configured, schema).at("pass") == true,
                  "Each translated rectangular visitor is independently valid");
          const auto report = dock_at_port(station, visitor, configured, schema);
          certified_candidate_outcome(report, fits, 1);
          if (!fits) {
            DockOptions options;
            options.matchingAirlock = false;
            const auto disabled = dock_at_port(station, visitor, configured,
                                               schema, options);
            const auto &checks = disabled.at("data").at("checks");
            require(disabled.at("pass") == true &&
                        checks.at("c").at("status") == "DISABLED" &&
                        checks.at("c").at("details") == report.at("data").at("checks").at("c").at("details") &&
                        !has_issue(disabled, "dock_no_matching_airlock") &&
                        !has_issue(disabled, "pending_F21"),
                    "Matching alone accounts for each rectangular alignment failure");
          }
        }
      }
    }
  });
  suite.run("full real control certifies while old distant geometry fails c", [&] {
    require(validate(aligned_visitor().dump(), orthogonal, schema).at("pass") == true,
            "Translated real visitor independently passes structural validation");
    const auto station = orthogonal_station();
    const auto positive = dock_at_port(station, aligned_visitor(), orthogonal, schema);
    require(positive.at("pass") == true && positive.at("data").at("pending") == false,
            "All default F18 checks certify the real aligned fixture");
    const auto negative = dock_at_port(station, visitor(), orthogonal, schema);
    require(negative.at("pass") == false &&
                negative.at("data").at("checks").at("c").at("status") == "FAIL" &&
                negative.at("data").at("checks").at("a").at("status") == "PASS" &&
                negative.at("data").at("checks").at("b").at("status") == "PASS" &&
                negative.at("data").at("checks").at("d").at("status") == "PASS" &&
                has_issue(negative, "dock_no_matching_airlock") &&
                !has_issue(negative, "pending_F21"),
            "The original ten-cell separation is a precise alignment negative");
  });
  suite.run("aligned 52 metre visitor still has no port size envelope", [&] {
    auto visitor = aligned_visitor();
    for (int x = 0; x < 26; ++x)
      visitor["decks"][0]["floors"][std::to_string(x) + ",15"] = true;
    const auto checked = validate(visitor.dump(), orthogonal, schema);
    require(checked.at("pass") == true &&
                checked.at("data").at("definition").at("derived").at("widthM") == 52,
            "The large visitor has real connected material and valid structure");
    const auto report = dock_at_port(orthogonal_station(), visitor, orthogonal, schema);
    require(report.at("pass") == true && !report.at("data").contains("hangar") &&
                report.at("data").at("checks").at("c").at("status") == "PASS",
            "Large aligned ships certify at a port without an invented size cap");
  });
  suite.run("complete docking keeps full-width sparse-grid coordinates", [&] {
    constexpr std::uint64_t high = 1ULL << 32;
    // Translate every floor and module together to retain the complete
    // crew routes and clear approaches. A shift of 2^32 preserves all low
    // 32 bits, so a distant visitor must not appear locally aligned.
    const auto translate = [](Json design, std::uint64_t dx,
                              std::uint64_t dy) {
      for (auto &deck : design["decks"]) {
        Json floors = Json::object();
        for (const auto &[key, value] : deck.at("floors").items()) {
          const auto comma = key.find(',');
          const auto x = std::stoull(key.substr(0, comma)) + dx;
          const auto y = std::stoull(key.substr(comma + 1)) + dy;
          floors[std::to_string(x) + "," + std::to_string(y)] = value;
        }
        deck["floors"] = std::move(floors);
        for (auto &module : deck["modules"]) {
          module["x"] = module.at("x").get<std::uint64_t>() + dx;
          module["y"] = module.at("y").get<std::uint64_t>() + dy;
        }
      }
      return design;
    };

    struct Placement {
      std::uint64_t dx;
      std::uint64_t dy;
      bool fits;
    };
    // The local port is at (6,11), and the visitor airlock is at (6,10).
    // These offsets give inclusive endpoints, coincidence, displacement
    // beyond one cell, and a diagonal despite a shared low-bit origin.
    constexpr std::array<Placement, 7> placements{{
        {0, 0, true}, {0, 1, true}, {0, 2, true}, {0, 3, false},
        {1, 0, false}, {1, 1, true}, {2, 1, false},
    }};

    for (bool high_x : {true, false}) {
      auto data = orthogonal.data();
      // Keep the grid capacity in the supported exact integer range. Only
      // the authored hull cells are present, even on this very wide grid.
      data["grid"] = {{"w", high_x ? high + 64 : 64},
                      {"h", high_x ? 64 : high + 64}};
      const auto configured = changed_rules(data, schema);
      const auto dx = high_x ? high : 0;
      const auto dy = high_x ? 0 : high;
      const auto local_host = orthogonal_station();
      const auto local_ship = aligned_visitor();
      const auto distant_host = translate(local_host, dx, dy);
      const auto distant_ship = translate(local_ship, dx, dy);

      const auto check = [&](const Json &station, const Json &visitor,
                             bool fits) {
        require(validate(station.dump(), configured, schema).at("pass") == true &&
                    validate(visitor.dump(), configured, schema).at("pass") == true,
                "Sparse placement must preserve both complete designs");
        const auto report = dock_at_port(station, visitor, configured, schema);
        certified_candidate_outcome(report, fits, 1);

        DockOptions options;
        options.matchingAirlock = false;
        const auto disabled =
            dock_at_port(station, visitor, configured, schema, options);
        const auto &checks = report.at("data").at("checks");
        const auto &disabled_checks = disabled.at("data").at("checks");
        require(disabled.at("pass") == true &&
                    disabled.at("data").at("pending") == false &&
                    disabled_checks.at("c").at("enabled") == false &&
                    disabled_checks.at("c").at("status") == "DISABLED" &&
                    disabled_checks.at("c").at("details") ==
                        checks.at("c").at("details") &&
                    !has_issue(disabled, "dock_no_matching_airlock") &&
                    !has_issue(disabled, "pending_F21"),
                "Only enabled matching can reject the sparse placement");
        for (const auto *other : {"a", "b", "d"})
          require(disabled_checks.at(other) == checks.at(other),
                  "Translation and matching do not change the other checks");
      };

      for (const auto &[x, y, fits] : placements)
        check(distant_host, translate(distant_ship, x, y), fits);
      check(local_host, distant_ship, false);
      check(distant_host, local_ship, false);
    }
  });
  suite.run("sparse grid preserves the exact one-cell port boundary", [&] {
    constexpr std::uint64_t base = 1ULL << 52;
    auto data = active.data();
    data["grid"] = {{"w", base + 8}, {"h", 1}};
    for (auto &part : data["parts"])
      part["h"] = 1;
    const auto place = [](std::string_view build_type, std::string_view part,
                          std::uint64_t x, unsigned width) {
      auto blueprint = blank(build_type);
      add_module(blueprint, part, 0, 0);
      auto &deck = blueprint["decks"][0];
      deck["modules"][0]["x"] = x;
      for (unsigned column = 0; column < width; ++column)
        deck["floors"][std::to_string(x + column) + ",0"] = true;
      return blueprint;
    };
    const auto station = place("station", "dockingPort", base + 1, 1);

    // The port centre is (base + 1.5, 0.5). A 1x1 airlock at (base, 0)
    // is exactly one cell away; rounding both centres to doubles gives two.
    dimensions(data, 1, 1, 1, 1);
    const auto single = changed_rules(data, schema);
    outcome(run(station, place("ship", "airlock", base, 1), single, schema),
            true);

    // A 2x1 airlock centred at base + 2 is half a cell away. Moving it
    // one cell right makes the gap 1.5, which would round down to one.
    dimensions(data, 1, 1, 2, 1);
    const auto wide = changed_rules(data, schema);
    outcome(run(station, place("ship", "airlock", base + 1, 2), wide, schema),
            true);
    outcome(run(station, place("ship", "airlock", base + 2, 2), wide, schema),
            false, 1, 1, 1, 1, 0);
  });
  suite.run("sparse column distinguishes signed half-cell and distant offsets", [&] {
    constexpr std::uint64_t base = 1ULL << 52;
    auto data = active.data();
    data["grid"] = {{"w", 1}, {"h", base + 8}};
    for (auto &part : data["parts"])
      part["w"] = 1;
    const auto place = [](std::string_view build_type, std::string_view part,
                          std::uint64_t y, unsigned height) {
      auto blueprint = blank(build_type);
      add_module(blueprint, part, 0, 0);
      auto &deck = blueprint["decks"][0];
      deck["modules"][0]["y"] = y;
      for (unsigned row = 0; row < height; ++row)
        deck["floors"]["0," + std::to_string(y + row)] = true;
      return blueprint;
    };
    const auto high_port = place("station", "dockingPort", base + 1, 1);
    const auto low_port = place("station", "dockingPort", 1, 1);
    dimensions(data, 1, 1, 1, 1);
    const auto single = changed_rules(data, schema);

    // Equal footprints: the high port and airlock can share a column and
    // differ by exactly one cell in either direction. At two cells they fail.
    for (const auto y : {base, base + 2})
      outcome(run(high_port, place("ship", "airlock", y, 1), single, schema), true);
    for (const auto y : {base - 1, base + 3})
      outcome(run(high_port, place("ship", "airlock", y, 1), single, schema),
              false, 1, 1, 1, 1, 0);

    // The low and high placements have identical low 32 bits. Neither an
    // absolute-coordinate narrowing nor subtracting in a narrow type can
    // turn their enormous separation into a coincident centre.
    outcome(run(high_port, place("ship", "airlock", 1, 1), single, schema),
            false, 1, 1, 1, 1, 0);
    outcome(run(low_port, place("ship", "airlock", base + 1, 1), single, schema),
            false, 1, 1, 1, 1, 0);

    // The port centre is at base + 1.5. For a 1x2 visitor airlock,
    // centres at base + 1 and base + 2 are within the bound, whereas
    // centres at base and base + 3 are outside, despite binary64 rounding.
    dimensions(data, 1, 1, 1, 2);
    const auto tall = changed_rules(data, schema);
    for (const auto y : {base, base + 1})
      outcome(run(high_port, place("ship", "airlock", y, 2), tall, schema), true);
    for (const auto y : {base - 1, base + 2})
      outcome(run(high_port, place("ship", "airlock", y, 2), tall, schema),
              false, 1, 1, 1, 1, 0);
  });
  suite.run(
      "large catalogue footprints retain exact centres on a sparse grid", [&] {
        constexpr std::uint64_t base = 1ULL << 52;
        constexpr std::uint64_t grid_width = 2 * base - 1;
        auto data = active.data();
        data["grid"] = {{"w", grid_width}, {"h", 1}};
        for (auto &part : data["parts"]) {
          part["h"] = 1;
          if (part.at("id") == "dockingPort")
            part["w"] = 1;
        }

        // The host centre is base + 0.5. Unlike a nearby small airlock,
        // the long visitor footprint reaches this centre from a tiny origin.
        // Its missing hull support is deliberately left for structural check
        // (a).
        auto station = blank("station");
        add_module(station, "dockingPort", 0, 0);
        station["decks"][0]["modules"][0]["x"] = base;
        station["decks"][0]["floors"][std::to_string(base) + ",0"] = true;

        for (bool odd_width : {true, false}) {
          // Odd width 2*base-9 centres exactly at base+0.5 for x=5.
          // Even width 2*base-8 centres at base or base+1 for x=4 or 5.
          for (auto &part : data["parts"])
            if (part.at("id") == "airlock")
              part["w"] = grid_width - (odd_width ? 8 : 7);
          const auto configured = changed_rules(data, schema);

          for (int x : {3, 4, 5, 6, 7}) {
            const bool fits = x >= 4 && x <= (odd_width ? 6 : 5);
            const auto visitor = ship(x, 0);
            const auto report = run(station, visitor, configured, schema);
            outcome(report, fits, 1, 1, 1, 1, fits ? 1 : 0);

            // Measuring the complete catalogue footprint must not imply that
            // the unsupported hull is now structurally sound.
            const auto &checks = report.at("data").at("checks");
            const auto &structural =
                checks.at("a").at("details").at("structuralIssues");
            constexpr std::string_view path =
                "/visitor/blueprint/decks/0/modules/0";
            const auto missing_floor = [&](const Json &item) {
              return item.at("code") == "missing_floor" &&
                     item.at("path") == path && item.at("severity") == "error";
            };
            require(std::any_of(structural.begin(), structural.end(),
                                missing_floor) &&
                        !has_issue(report, "missing_floor", path),
                    "Sparse hull support is measured but not enforced with (a) "
                    "disabled");

            auto options = isolated();
            options.structural = true;
            const auto enforced = dock(station.dump(), 0, 1, visitor.dump(),
                                       configured, schema, options);
            require(enforced.at("pass") == false &&
                        enforced.at("data").at("pending") == false &&
                        enforced.at("data").at("checks").at("a").at("status") ==
                            "FAIL" &&
                        enforced.at("data").at("checks").at("c") ==
                            checks.at("c") &&
                        std::any_of(enforced.at("issues").begin(),
                                    enforced.at("issues").end(), missing_floor),
                    "Enforcing structural support blocks docking without "
                    "changing alignment");
          }
        }
      });
  return suite.finish();
}
