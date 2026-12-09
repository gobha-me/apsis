#include "dock_test_support.hpp"

#include <string>

namespace {
using namespace dock_test;

Json canonical(std::string_view stem, const RulesSnapshot &active,
               const SchemaSet &schema) {
  const auto loaded = import_definition(
      read("fixtures/v3/apsis-" + std::string(stem) + "-definition-v3.json"),
      active, schema);
  require(loaded.ok(), "canonical docking fixture must import");
  return loaded.value->definition;
}

void rejected_early(const Json &report, std::string_view code,
                    std::string_view path) {
  require(report.at("status") == "FAIL" && report.at("pass") == false,
          "invalid docking request must fail the public result envelope");
  require(report.at("data").is_null(),
          "invalid docking request must return before constructing check data");
  require(has_issue(report, code, path),
          "invalid docking request must identify its specific public fault");
}

RulesSnapshot with_hangar_limits(const RulesSnapshot &active,
                                 const SchemaSet &schema, int width,
                                 int length) {
  auto changed = active.data();
  for (auto &part : changed["parts"]) {
    if (part.at("id") != "stationHangar")
      continue;
    part["docking"]["maxWidthM"] = width;
    part["docking"]["maxLengthM"] = length;
  }
  auto loaded = load_rules(changed.dump(), schema);
  require(loaded.ok(), "rule-defined hangar envelope must load");
  return std::move(*loaded.value);
}
} // namespace

int main() {
  using namespace dock_test;
  const auto schema = schemas();
  const auto active = rules(schema);
  const auto anchorage = canonical("wayfarer-anchorage", active, schema);
  const auto skiff = canonical("skiff", active, schema);
  const auto wren = canonical("wren", active, schema);
  Suite suite;

  suite.run("docking checks names at the grapheme cap for each participant", [&] {
    const auto exported_host =
        import_definition(station().dump(), active, schema);
    require(exported_host.ok(), "station must export as a v4 definition");
    auto host = exported_host.value->definition;
    auto ship = visitor();

    // Each repetition contributes four clusters on each side.
    std::string host_name;
    std::string visitor_name;
    for (int i = 0; i < 20; ++i) {
      host_name += "A\U0001F680e\u0301\U0001F1FA\U0001F1F8";
      visitor_name += "B\U0001F44D\U0001F3FD"
                      "\U0001F469\U0001F3FD\u200D\U0001F680"
                      "1\uFE0F\u20E3";
    }
    host["blueprint"]["name"] = host_name;
    ship["name"] = visitor_name;
    const auto at_limit = dock_at_port(host, ship, active, schema);
    require(at_limit.at("data").is_object() &&
                at_limit.at("data").at("checks").contains("c") &&
                !has_issue(at_limit, "field_limit"),
            "both 80-cluster names must reach docking checks");

    auto long_host = host;
    long_host["blueprint"]["name"] = host_name + "x";
    auto long_ship = ship;
    long_ship["name"] = visitor_name + "x";
    for (const auto &[report, path] :
         {std::pair{dock_at_port(long_host, ship, active, schema),
                    "/host/blueprint/name"},
          std::pair{dock_at_port(host, long_ship, active, schema),
                    "/visitor/name"}}) {
      rejected_early(report, "field_limit", path);
      const auto &issues = report.at("issues");
      require(std::any_of(issues.begin(), issues.end(), [&](const Json &item) {
                return item.at("code") == "field_limit" &&
                       item.at("severity") == "error" && item.at("path") == path;
              }),
              "the 81st cluster must produce an error at " + std::string(path));
    }
  });

  suite.run("K05 matching airlock must face exterior rather than floor", [&] {
    const auto station = orthogonal_station();
    const auto rules = orthogonal_rules(active, schema);
    const auto baseline = dock_at_port(station, aligned_visitor(), rules, schema);
    require(baseline.at("data").at("checks").at("c").at("status") ==
                "PASS" &&
                baseline.at("data")
                        .at("checks")
                        .at("c")
                        .at("details")
                        .at("exteriorOutwardCount") == 1,
            "baseline visitor must have one compatible exterior airlock");
    auto inward = visitor();
    inward["decks"][0]["floors"]["1,5"] = true;
    const auto report =
        dock_at_port(station, aligned_visitor(std::move(inward)), rules, schema);
    const auto &check = report.at("data").at("checks").at("c");
    require(check.at("status") == "FAIL" &&
                check.at("details").at("airlockCount") == 1 &&
                check.at("details").at("compatibleInterfaceCount") == 1 &&
                check.at("details").at("exteriorOutwardCount") == 0,
            "floor in front must disqualify a matching visitor airlock");
    require(has_issue(report, "dock_no_matching_airlock",
                      "/visitor/blueprint/decks") &&
                !has_issue(report, "pending_F21"),
            "an inward-facing airlock must fail instead of becoming a candidate");
  });

  suite.run("K08 a non-station host returns null data before docking", [&] {
    auto host = station();
    host["buildType"] = "ship";
    rejected_early(dock_at_port(host, visitor(), active, schema),
                   "invalid_docking_host", "/host/blueprint/buildType");
  });

  suite.run("K09 a non-ship visitor returns null data before docking", [&] {
    auto ship = visitor();
    ship["buildType"] = "station";
    rejected_early(dock_at_port(station(), ship, active, schema),
                   "invalid_docking_visitor", "/visitor/blueprint/buildType");
  });

  suite.run("K10 a real non-docking module is rejected without an exception",
            [&] {
              // The reactor exists, but has no docking record. Do not catch an
              // exception here: an escaping Json::out_of_range fails this case.
              const auto report = dock(station().dump(), 0, 2, visitor().dump(),
                                       active, schema);
              rejected_early(report, "invalid_docking_target", "/target");
            });

  suite.run("K18 a station airlock is excluded by active targetKinds", [&] {
    require(active.data().at("docking").at("targetKinds") ==
                Json::array({"port", "hangar"}),
            "real rules admit ports and hangars as station targets");
    // Unlike K10, this real target has a docking record with kind airlock.
    rejected_early(dock(station().dump(), 0, 4, visitor().dump(), active, schema),
                   "invalid_docking_target",
                   "/host/blueprint/decks/0/modules/3");
  });

  suite.run("port alignment requires the actual selected deck and module ID", [&] {
    auto station = orthogonal_station();
    auto ship = aligned_visitor();
    const auto add_upper_deck = [](Json &design, std::string_view part,
                                   int rotation) {
      add_module(design, "ladder", 8, 10);
      auto upper = blank();
      upper["nextId"] = design.at("nextId");
      fill_rectangle(upper, 6, 10, 3, 2);
      add_module(upper, "ladder", 8, 10);
      const auto id = add_module(upper, part, 6, 11, rotation);
      design["nextId"] = upper.at("nextId");
      design["decks"].push_back(std::move(upper["decks"][0]));
      return id;
    };
    const auto lower_port = station.at("decks")
                                .at(0)
                                .at("modules")
                                .back()
                                .at("id")
                                .get<std::uint64_t>();
    const auto upper_port = add_upper_deck(station, "dockingPort", 0);
    add_upper_deck(ship, "airlock", 1);

    // Both ports have the same centre, and both visitor decks have a real
    // qualifying airlock. Swapping only the selector's deck and module ID
    // must neither select the port on the requested deck nor silently switch
    // to the deck on which the supplied ID actually occurs.
    auto data = orthogonal_rules(active, schema).data();
    for (const auto *severity : {"error", "warning"}) {
      data["validation"]["checks"]["docking"]["severity"] = severity;
      const auto configured = load_rules(data.dump(), schema);
      require(configured.ok(), "The active docking severity must load");
      const auto &rules = *configured.value;
      require(validate(station.dump(), rules, schema).at("pass") == true &&
                  validate(ship.dump(), rules, schema).at("pass") == true,
              "Both complete two-deck designs are structurally valid");
      for (const auto deck : {std::size_t{0}, std::size_t{1}}) {
        const auto correct_id = deck == 0 ? lower_port : upper_port;
        const auto wrong_id = deck == 0 ? upper_port : lower_port;
        const auto correct =
            dock(station.dump(), deck, correct_id, ship.dump(), rules, schema);
        const auto &result = correct.at("data");
        const auto &matching = result.at("checks").at("c");
        require(correct.at("pass") == true && result.at("pending") == false &&
                    result.at("target").at("deck") == deck &&
                    result.at("target").at("moduleId") == correct_id &&
                    matching.at("status") == "PASS" &&
                    matching.at("details").at("airlockCount") == 2 &&
                    matching.at("details").at("sameDeckExteriorCount") == 1 &&
                    matching.at("details").at("alignedAirlockCount") == 1,
                "Each real target has precisely one aligned same-deck candidate");

        DockOptions disabled;
        disabled.structural = false;
        disabled.portReachability = false;
        disabled.matchingAirlock = false;
        disabled.approachClearance = false;
        for (const auto &options : {DockOptions{}, disabled}) {
          const auto rejected = dock(station.dump(), deck, wrong_id,
                                     ship.dump(), rules, schema, options);
          rejected_early(rejected, "invalid_docking_target", "/target");
          const auto &issues = rejected.at("issues");
          require(std::count_if(issues.begin(), issues.end(),
                                [&](const Json &item) {
                                  return item.at("code") ==
                                             "invalid_docking_target" &&
                                         item.at("path") == "/target" &&
                                         item.at("severity") == severity;
                                }) == 1 &&
                      !has_issue(rejected, "dock_no_matching_airlock") &&
                      !has_issue(rejected, "pending_F21"),
                  "Invalid target identity rejects before alignment, even with "
                  "warning severity or every F18 check disabled");
        }
      }
    }
  });

  suite.run("saved equal interfaces must still be declared by active rules", [&] {
    auto data = orthogonal_rules(active, schema).data();
    data["validation"]["checks"]["docking"]["severity"] = "warning";
    auto previous_data = data;
    previous_data["docking"]["interfaces"].push_back("legacyHatch");
    const auto previous = load_rules(previous_data.dump(), schema);
    require(previous.ok(), "The earlier interface catalogue must load");

    const auto station = orthogonal_station();
    const auto ship = aligned_visitor();
    auto old_station = station;
    auto old_ship = ship;
    old_station["decks"][0]["modules"][4]["interface"] = "legacyHatch";
    old_ship["decks"][0]["modules"][3]["interface"] = "legacyHatch";
    const auto saved_station =
        import_definition(old_station.dump(), *previous.value, schema);
    const auto saved_ship =
        import_definition(old_ship.dump(), *previous.value, schema);
    require(saved_station.ok() && saved_ship.ok(),
            "Both saved definitions used a formerly declared interface");
    const auto &host_wrapper = saved_station.value->definition;
    const auto &ship_wrapper = saved_ship.value->definition;

    // These centres are exactly one cell apart on the same deck. With the
    // historical catalogue, their equal interface was genuinely compatible.
    const auto historical =
        dock_at_port(host_wrapper, ship_wrapper, *previous.value, schema);
    require(historical.at("pass") == true &&
                historical.at("data").at("checks").at("c").at("status") == "PASS" &&
                historical.at("data").at("checks").at("c").at("details").at(
                    "alignedAirlockCount") == 1,
            "Historical wrappers must demonstrate a real resolved match");

    DockOptions disabled;
    disabled.structural = false;
    disabled.portReachability = false;
    disabled.matchingAirlock = false;
    disabled.approachClearance = false;

    for (bool explicit_policy : {true, false}) {
      if (!explicit_policy)
        data["docking"].erase("alignment");
      const auto current = load_rules(data.dump(), schema);
      require(current.ok(), "Both current v4 policy forms must load");
      const auto &rules = *current.value;
      const auto control = dock_at_port(station, ship, rules, schema);
      require(control.at("pass") == true &&
                  control.at("data").at("checks").at("c").at("status") == "PASS",
              "An unchanged declared-interface alignment is still certified");

      // An invalid interface is an import error, not a soft matching
      // failure. Even two identical revoked names cannot certify alignment.
      for (bool wrapped : {false, true}) {
        for (unsigned mask : {1U, 2U, 3U}) {
          const bool bad_host = (mask & 1U) != 0;
          const bool bad_visitor = (mask & 2U) != 0;
          const auto &host_input =
              bad_host ? (wrapped ? host_wrapper : old_station) : station;
          const auto &visitor_input =
              bad_visitor ? (wrapped ? ship_wrapper : old_ship) : ship;
          const std::string base = wrapped ? "/blueprint/decks/" : "/decks/";
          const auto host_path = "/host" + base + "0/modules/4/interface";
          const auto visitor_path = "/visitor" + base + "0/modules/3/interface";

          for (const auto &options : {DockOptions{}, disabled}) {
            const auto report =
                dock_at_port(host_input, visitor_input, rules, schema, options);
            rejected_early(report, "invalid_interface",
                           bad_host ? host_path : visitor_path);
            const auto &issues = report.at("issues");
            const auto invalid = [](const Json &item) {
              return item.at("code") == "invalid_interface";
            };
            require(std::count_if(issues.begin(), issues.end(), invalid) ==
                        static_cast<int>(bad_host) + static_cast<int>(bad_visitor) &&
                        has_issue(report, "invalid_interface", host_path) == bad_host &&
                        has_issue(report, "invalid_interface", visitor_path) == bad_visitor &&
                        std::all_of(issues.begin(), issues.end(), [&](const Json &item) {
                          return !invalid(item) || item.at("severity") == "error";
                        }) &&
                        report.at("rulesSha256") == rules.sha256() &&
                        !has_issue(report, "dock_no_matching_airlock") &&
                        !has_issue(report, "pending_F21"),
                    "Both inputs are checked against active interfaces before "
                    "alignment, regardless of saved rules or F18 switches");
          }
        }
      }
    }
  });

  suite.run("K12 exactly two visitor decks fit the hangar deck cap", [&] {
    auto ship = skiff.at("blueprint");
    const auto ladder_id = add_module(ship, "ladder", 13, 10);
    ship["decks"].push_back(
        {{"name", "Linked upper deck"},
         {"floors", {{"13,10", true}}},
         {"modules", Json::array({{{"id", ladder_id + 1},
                                   {"type", "ladder"},
                                   {"x", 13},
                                   {"y", 10},
                                   {"r", 0}}})}});
    ship["nextId"] = ladder_id + 2;
    require(validate(ship.dump(), active, schema).at("pass") == true,
            "the boundary visitor must have valid paired ladders and structure");
    const auto report =
        dock(anchorage.dump(), 1, 15, ship.dump(), active, schema);
    const auto &hangar = report.at("data").at("hangar");
    require(hangar.at("maxDecks") == 2 &&
                hangar.at("visitorDeckCount") == 2 &&
                hangar.at("deckCountFits") == true &&
                !has_issue(report, "dock_hangar_deck_limit"),
            "the documented maximum deck count is inclusive");
    require(report.at("data").at("checks").at("a").at("status") ==
                "PASS",
            "the deck endpoint must not be masked by a structural fault");
  });

  suite.run("K14 failed docking checks block even at warning severity", [&] {
    auto changed = orthogonal_rules(active, schema).data();
    changed["validation"]["checks"]["docking"]["severity"] = "warning";
    auto loaded = load_rules(changed.dump(), schema);
    require(loaded.ok(), "warning docking severity must load as real rules");
    auto ship = aligned_visitor();
    ship["decks"][0]["modules"][3]["interface"] = "cargo";
    const auto report =
        dock_at_port(orthogonal_station(), ship, *loaded.value, schema);
    require(has_issue(report, "dock_no_matching_airlock"),
            "the compatible-interface check must detect the authored fault");
    require(std::all_of(report.at("issues").begin(), report.at("issues").end(),
                        [](const Json &item) {
                          return item.at("severity") != "error";
                        }) &&
                report.at("data").at("pending") == false,
            "only failed-check state may block this warning-only request");
    const auto &checks = report.at("data").at("checks");
    require(checks.at("c").at("status") == "FAIL" &&
                checks.at("a").at("status") == "PASS" &&
                checks.at("b").at("status") == "PASS" &&
                checks.at("d").at("status") == "PASS",
            "only the actual interface check must fail");
    require(report.at("status") == "FAIL" && report.at("pass") == false,
            "warning-only failed check must not produce a docking PASS");
  });

  suite.run("aligned docking preserves ordinary port and hatch overlap faults", [&] {
    // Both designs have the usual reachable, clear exterior docking geometry.
    // Put seats under the selected port and matching airlock, respectively.
    // Order seats first so that the ordinary overlap issue is attributed to
    // the docking module itself, not an unrelated module's path.
    auto host = orthogonal_station();
    auto visitor = aligned_visitor();
    const auto host_seat = add_module(host, "shuttleSeats", 6, 11);
    const auto visitor_seat = add_module(visitor, "shuttleSeats", 6, 10);
    auto &host_modules = host["decks"][0]["modules"];
    auto &visitor_modules = visitor["decks"][0]["modules"];
    std::swap(host_modules[4], host_modules[5]);
    std::swap(visitor_modules[3], visitor_modules[5]);

    auto rule_data = orthogonal_rules(active, schema).data();
    const auto overlaps = [](const Json &issues) {
      Json result = Json::array();
      for (const auto &issue : issues)
        if (issue.at("code") == "module_overlap")
          result.push_back(issue);
      return result;
    };
    for (const std::string severity : {"error", "warning"}) {
      rule_data["validation"]["checks"]["invalid_blueprint"]["severity"] =
          severity;
      const auto loaded = load_rules(rule_data.dump(), schema);
      require(loaded.ok(), "Both ordinary structural severities load");
      const auto &rules = *loaded.value;

      const auto host_issues = overlaps(validate(host.dump(), rules, schema)
                                            .at("issues"));
      const auto visitor_issues = overlaps(validate(visitor.dump(), rules, schema)
                                               .at("issues"));
      require(host_issues.size() == 1 && visitor_issues.size() == 1,
              "Each standalone blueprint has one ordinary overlap");
      const auto expected_issue = [&](const Json &ordinary, std::string prefix,
                                      std::uint64_t id, std::uint64_t seat) {
        require(ordinary.at("path") == "/blueprint/decks/0/modules/5" &&
                    ordinary.at("severity") == severity &&
                    ordinary.at("details") ==
                        Json{{"deck", 0}, {"moduleId", id},
                             {"otherModuleId", seat},
                             {"rule", "/validation/checks/invalid_blueprint"}},
                "Ordinary overlap retains both IDs and its structural rule");
        auto result = ordinary;
        result["path"] = prefix + ordinary.at("path").get<std::string>();
        return result;
      };
      const auto expected = Json::array({
          expected_issue(host_issues[0], "/host", 5, host_seat),
          expected_issue(visitor_issues[0], "/visitor", 4, visitor_seat)});

      for (bool structural : {false, true}) {
        for (bool matching : {false, true}) {
          for (bool target_checks : {false, true}) {
            DockOptions options;
            options.structural = structural;
            options.matchingAirlock = matching;
            options.portReachability = target_checks;
            options.approachClearance = target_checks;
            const auto report = dock_at_port(host, visitor, rules, schema, options);
            const auto &data = report.at("data");
            const auto &checks = data.at("checks");
            const bool blocked = structural && severity == "error";
            require(report.at("pass") == !blocked &&
                        report.at("status") == (blocked ? "FAIL" : "PASS") &&
                        data.at("pending") == false &&
                        checks.at("a").at("status") ==
                            (!structural ? "DISABLED" : blocked ? "FAIL" : "PASS") &&
                        checks.at("c").at("status") ==
                            (matching ? "PASS" : "DISABLED") &&
                        checks.at("c").at("details").at("alignedAirlockCount") == 1 &&
                        !has_issue(report, "dock_no_matching_airlock") &&
                        !has_issue(report, "pending_F21"),
                    "Overlap legality is independent of resolved alignment");
            for (const auto *check : {"b", "d"})
              require(checks.at(check).at("status") ==
                          (target_checks ? "PASS" : "DISABLED"),
                      "Overlap does not obstruct the target approach or access");
            require(overlaps(checks.at("a").at("details").at("structuralIssues")) ==
                        expected &&
                        overlaps(report.at("issues")) ==
                            (structural ? expected : Json::array()),
                    "Matching and target switches preserve both ordinary findings; "
                    "only disabling structural omits them from the public issues");
          }
        }
      }
    }
  });

  suite.run("S2 unrotated Skiff fit is definite without pending_F19", [&] {
    const auto report =
        dock(anchorage.dump(), 1, 15, skiff.dump(), active, schema);
    const auto &hangar = report.at("data").at("hangar");
    const auto &matching = report.at("data").at("checks").at("c");
    require(hangar.at("visitorWidthM") == 6 &&
                hangar.at("visitorLengthM") == 10 &&
                hangar.at("maxWidthM") == 10 &&
                hangar.at("maxLengthM") == 18,
            "canonical Skiff must fit the installed envelope without rotation");
    require(hangar.at("widthLengthFit") == true &&
                !has_issue(report, "pending_F19") &&
                has_issue(report, "pending_F21"),
            "definite unrotated fit must leave only alignment uncertified");
    require(matching.at("status") == "PENDING" &&
                matching.at("details") == Json{{"airlockCount", 1},
                                               {"compatibleInterfaceCount", 1},
                                               {"exteriorOutwardCount", 1}},
            "hangar alignment stays pending with its candidate counts");
  });

  suite.run(
      "fitting hangar rejects an incompatible airlock only with c enabled",
      [&] {
        auto ship = skiff.at("blueprint");
        auto &modules = ship.at("decks").at(0).at("modules");
        const auto airlock = std::find_if(
            modules.begin(), modules.end(),
            [](const Json &module) { return module.at("type") == "airlock"; });
        require(airlock != modules.end(), "Skiff must have a visitor airlock");
        (*airlock)["interface"] = "cargo";
        require(validate(ship.dump(), active, schema).at("pass") == true,
                "Changing the interface preserves Skiff structure");

        const auto failed =
            dock(anchorage.dump(), 1, 15, ship.dump(), active, schema);
        const auto &data = failed.at("data");
        const auto &hangar = data.at("hangar");
        const auto &checks = data.at("checks");
        const auto &matching = checks.at("c");
        const Json counts = {{"airlockCount", 1},
                             {"compatibleInterfaceCount", 0},
                             {"exteriorOutwardCount", 0}};
        require(hangar.at("widthLengthFit") == true &&
                    hangar.at("deckCountFits") == true &&
                    checks.at("a").at("status") == "PASS" &&
                    checks.at("b").at("status") == "PASS" &&
                    checks.at("d").at("status") == "PASS",
                "Skiff fits the hangar and passes the other docking checks");
        require(failed.at("pass") == false && data.at("pending") == false &&
                    matching.at("enabled") == true &&
                    matching.at("status") == "FAIL" &&
                    matching.at("details") == counts &&
                    !has_issue(failed, "pending_F21"),
                "The incompatible airlock causes a definite hangar failure");
        const auto &issues = failed.at("issues");
        const auto issue =
            std::find_if(issues.begin(), issues.end(), [](const Json &item) {
              return item.at("code") == "dock_no_matching_airlock";
            });
        require(issue != issues.end() && issue->at("severity") == "error" &&
                    issue->at("path") == "/visitor/blueprint/decks" &&
                    issue->at("details") ==
                        Json{{"check", "c"}, {"interface", "standard"}},
                "The hangar reports its matching error and required interface");

        DockOptions options;
        options.matchingAirlock = false;
        const auto disabled =
            dock(anchorage.dump(), 1, 15, ship.dump(), active, schema, options);
        const auto &disabled_data = disabled.at("data");
        const auto &disabled_matching = disabled_data.at("checks").at("c");
        require(disabled.at("pass") == true &&
                    disabled_data.at("pending") == false &&
                    disabled_data.at("hangar") == hangar &&
                    disabled_matching.at("enabled") == false &&
                    disabled_matching.at("status") == "DISABLED" &&
                    disabled_matching.at("details") == counts &&
                    !has_issue(disabled, "dock_no_matching_airlock"),
                "Disabling c clears the only fault and preserves hangar fit");
      });

  suite.run("S2 swapped cardinal fit is definite without pending_F19", [&] {
    const auto narrow = with_hangar_limits(active, schema, 12, 8);
    const auto report =
        dock(anchorage.dump(), 1, 15, skiff.dump(), narrow, schema);
    const auto &hangar = report.at("data").at("hangar");
    require(hangar.at("visitorWidthM") == 6 &&
                hangar.at("visitorLengthM") == 10 &&
                hangar.at("maxWidthM") == 12 &&
                hangar.at("maxLengthM") == 8,
            "Skiff must fit only after exchanging width and length");
    require(hangar.at("widthLengthFit") == true &&
                !has_issue(report, "pending_F19") &&
                report.at("data").at("pending") == true &&
                report.at("pass") == false,
            "Luna cardinal fit is decided; only the independent F21 remains pending");
  });

  suite.run("S2 Wren exceeds both hangar orientations with a size error", [&] {
    const auto report =
        dock(anchorage.dump(), 1, 15, wren.dump(), active, schema);
    const auto &hangar = report.at("data").at("hangar");
    require(hangar.at("visitorWidthM") == 20 &&
                hangar.at("visitorLengthM") == 34 &&
                hangar.at("maxWidthM") == 10 &&
                hangar.at("maxLengthM") == 18,
            "Wren must exceed the real hangar in both orientations");
    require(hangar.at("widthLengthFit") == false,
            "definite oversize must return false rather than an unknown fit");
    require(!has_issue(report, "pending_F19"),
            "definite oversize must not await an irrelevant rotation decision");
    require(std::any_of(report.at("issues").begin(), report.at("issues").end(),
                        [](const Json &item) {
                          const auto code = item.at("code").get<std::string>();
                          return item.at("severity") == "error" &&
                                 code.starts_with("dock_hangar_") &&
                                 code != "dock_hangar_deck_limit";
                        }),
            "definite hangar oversize must expose a structured size error");
  });
  suite.run(
      "port clearance and exterior filters remain local to their deck", [&] {
        const auto configured = orthogonal_rules(active, schema);
        auto station = orthogonal_station();
        auto visitor = aligned_visitor();
        add_module(visitor, "airlock", 6, 13, 1); // Clear, but two cells away.

        // The selected port faces down from (6,11); the aligned hatch faces
        // left from (6,10). Put floor and a nonwalkable component directly
        // across each outward face in projection, but on deck one rather than
        // the selected deck zero. Paired ladders keep the upper rooms usable.
        const auto upper_room = [](Json &design, int x, int y, int w, int h,
                                   int seat_x, int seat_y) {
          add_module(design, "ladder", 8, 10);
          auto upper = blank();
          upper["nextId"] = design.at("nextId");
          fill_rectangle(upper, x, y, w, h);
          add_module(upper, "ladder", 8, 10);
          add_module(upper, "shuttleSeats", seat_x, seat_y);
          design["nextId"] = upper.at("nextId");
          design["decks"].push_back(std::move(upper["decks"][0]));
        };
        upper_room(station, 6, 10, 3, 4, 6, 12);
        upper_room(visitor, 4, 10, 5, 2, 5, 10);
        require(
            validate(station.dump(), configured, schema).at("pass") == true &&
                validate(visitor.dump(), configured, schema).at("pass") == true,
            "Projected obstructions on another deck leave both hulls valid");

        // Introduce the same projected floor cells on the docking deck, one
        // side at a time and then together. The visitor still has its clear
        // spare, so the only ordinary visitor fault is the obstructed hatch.
        for (bool host_blocked : {false, true}) {
          for (bool visitor_blocked : {false, true}) {
            auto host_case = station;
            auto visitor_case = visitor;
            if (host_blocked)
              host_case["decks"][0]["floors"]["6,12"] = true;
            if (visitor_blocked)
              visitor_case["decks"][0]["floors"]["5,10"] = true;

            const auto report =
                dock_at_port(host_case, visitor_case, configured, schema);
            const auto &data = report.at("data");
            const auto &checks = data.at("checks");
            const bool pass = !host_blocked && !visitor_blocked;
            require(
                report.at("pass") == pass &&
                    report.at("status") == (pass ? "PASS" : "FAIL") &&
                    data.at("pending") == false &&
                    !has_issue(report, "pending_F21") &&
                    !data.contains("hangar"),
                "Only obstructions on the selected deck affect port docking");
            require(checks.at("a").at("status") == (pass ? "PASS" : "FAIL") &&
                        checks.at("b").at("status") == "PASS" &&
                        checks.at("c").at("status") ==
                            (visitor_blocked ? "FAIL" : "PASS") &&
                        checks.at("d").at("status") ==
                            (host_blocked ? "FAIL" : "PASS"),
                    "Only the obstructed side affects its dedicated check");
            const auto &matching = checks.at("c").at("details");
            require(matching.at("airlockCount") == 2 &&
                        matching.at("compatibleInterfaceCount") == 2 &&
                        matching.at("exteriorOutwardCount") ==
                            (visitor_blocked ? 1 : 2) &&
                        matching.at("sameDeckExteriorCount") ==
                            (visitor_blocked ? 1 : 2) &&
                        matching.at("alignedAirlockCount") ==
                            (visitor_blocked ? 0 : 1) &&
                        checks.at("d").at("details").at("approachClear") ==
                            !host_blocked,
                    "An exterior candidate is counted using its own deck only");
            require(
                has_issue(report, "dock_blocked_approach",
                          "/host/blueprint/decks/0/modules/4") ==
                        host_blocked &&
                    has_issue(report, "blocked_approach",
                              "/visitor/blueprint/decks/0/modules/3") ==
                        visitor_blocked &&
                    has_issue(report, "dock_no_matching_airlock",
                              "/visitor/blueprint/decks") == visitor_blocked &&
                    !has_issue(report, "missing_airlock"),
                "Same-deck obstruction diagnoses the actual target or hatch");

            DockOptions options;
            options.structural = false;
            options.approachClearance = false;
            const auto isolated = dock_at_port(host_case, visitor_case,
                                               configured, schema, options);
            require(isolated.at("pass") == !visitor_blocked &&
                        isolated.at("data").at("checks").at("c") ==
                            checks.at("c") &&
                        !has_issue(isolated, "blocked_approach") &&
                        !has_issue(isolated, "dock_blocked_approach"),
                    "Disabling structural and approach reporting cannot change "
                    "deck-local exterior eligibility");
          }
        }
      });
  return suite.finish();
}
