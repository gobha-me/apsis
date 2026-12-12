#include "dock_test_support.hpp"

#include <string>

namespace {
using namespace dock_test;

std::size_t count(const Json &report, std::string_view code) {
  return static_cast<std::size_t>(std::count_if(
      report.at("issues").begin(), report.at("issues").end(),
      [&](const Json &item) { return item.at("code") == code; }));
}

void terminal_marker(const Json &report, std::string_view operation) {
  require(report.at("schema") == "apsis-shipyard-result-v1" &&
              report.at("operation") == operation &&
              report.at("status") == "FAIL" && report.at("pass") == false &&
              report.at("data").is_null(),
          "resource truncation must fail with the documented null data");
  require(report.at("issues").size() <= 128 &&
              count(report, "issues_truncated") == 1,
          "the public cap must retain exactly one marker within 128 slots");
  for (const auto &item : report.at("issues")) {
    if (item.at("code") != "issues_truncated")
      continue;
    require(item.at("severity") == "error" && item.at("path") == "" &&
                !item.at("message").get<std::string>().empty(),
            "the terminal marker must remain a readable root error");
    const auto &details = item.at("details");
    require(details.at("limit") == 128 &&
                details.at("suppressedAtLeast").is_number_integer() &&
                details.at("suppressedAtLeast").get<std::size_t>() >= 1,
            "the marker must expose its limit and omitted-issue lower bound");
  }
}

Json twelve_reactors(Json blueprint) {
  // Both public fixtures already have one reactor at (5,3). Twelve total
  // reactors produce exactly 66 pairwise overlaps, below the per-design cap.
  for (int i = 0; i < 11; ++i)
    add_module(blueprint, "microReactor", 5, 3);
  return blueprint;
}
} // namespace

int main() {
  using namespace dock_test;
  Suite suite;
  const auto schema = schemas();
  const auto active = rules(schema);

  suite.run("N10: carried craft truncation cannot become a ready warning", [&] {
    const auto imported = import_definition(
        read("fixtures/v3/apsis-kestrel-tender-definition-v3.json"), active,
        schema);
    require(imported.ok(), "canonical Kestrel Tender must import");
    auto source = imported.value->definition.at("blueprint");
    require(validate(source.dump(), active, schema).at("pass") == true,
            "canonical carrier must provide a passing control");
    bool changed = false;
    for (auto &deck : source["decks"]) {
      for (auto &module : deck["modules"]) {
        if (module.at("type") != "shuttleDock")
          continue;
        auto &craft = module["craft"];
        const auto first = craft.at("decks").at(0).at("modules").at(0);
        for (int i = 0; i < 200; ++i)
          add_module(craft, "microReactor", first.at("x").get<int>(), first.at("y").get<int>());
        changed = true;
      }
    }
    require(changed, "Kestrel must contain its canonical carried craft");
    const auto report = validate(source.dump(), active, schema);
    terminal_marker(report, "validate");
    require(report.at("issues").size() == 128 &&
                count(report, "module_overlap") > 0,
            "carried truncation must preserve its bounded diagnostic prefix");
    require(!has_issue(report, "carried_not_ready"),
            "truncation must stay terminal rather than becoming a carrier warning");
  });

  const auto host = twelve_reactors(station());
  const auto ship = twelve_reactors(visitor());

  suite.run("N16: combining two uncapped designs retains the shared prefix", [&] {
    const auto host_report = validate(host.dump(), active, schema);
    const auto ship_report = validate(ship.dump(), active, schema);
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    // The engine-less host lost its obsolete pending_F20 import warning: 68 -> 67.
    require(host_report.at("issues").size() == 67 &&
                !has_issue(host_report, "pending_F20") &&
                ship_report.at("issues").size() == 67 &&
                count(host_report, "module_overlap") == 66 &&
                count(ship_report, "module_overlap") == 66 &&
                !has_issue(host_report, "issues_truncated") &&
                !has_issue(ship_report, "issues_truncated"),
            "each twelve-reactor design must remain independently below the cap");
    const auto report = dock_at_port(host, ship, active, schema);
    terminal_marker(report, "dock");
    require(report.at("issues").size() == 128,
            "combined structural truncation must preserve 127 issues and marker");
    // The structural temporary contains 127 overlaps plus its marker. The
    // public shared cap also includes two earlier import warnings, leaving
    // 125 overlap slots; these warnings must not be silently discarded.
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    require(count(report, "module_overlap") == 125 &&
                count(report, "pending_F20") == 0 &&
                count(report, "pending_performance") == 2,
            "combined diagnostics must retain the overlap prefix and import warnings");
  });

  suite.run("N15: disabling structural checks cannot hide resource truncation", [&] {
    DockOptions options;
    options.structural = false;
    const auto report = dock_at_port(host, ship, active, schema, options);
    terminal_marker(report, "dock");
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    require(report.at("issues").size() == 3 &&
                count(report, "module_overlap") == 0 &&
                count(report, "pending_F20") == 0 &&
                count(report, "pending_performance") == 2,
            "disabled structural reporting must still retain the terminal marker");
  });

  suite.run("port-only clearance shares the issue cap", [&] {
    // Both designs have one reactor in their original fixtures. Twelve host
    // reactors and eleven visitor reactors produce 66 + 55 pairwise
    // overlaps. Three additional independent pairs bring this to 124 ordinary
    // findings.
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    // Setup moved: the shared cap now holds two import advisories instead of
    // three, so one more ordinary pair (at 10,7) keeps the exact 127 boundary.
    auto station = twelve_reactors(orthogonal_station());
    for (int x : {4, 6, 10}) {
      add_module(station, "microReactor", x, 7);
      add_module(station, "microReactor", x, 7);
    }
    auto ship = aligned_visitor();
    for (int i = 0; i < 10; ++i)
      add_module(ship, "microReactor", 9, 8);

    // The aligned airlock at (6,10) faces left. A connected hull spur
    // obstructs its approach without filling the adjacent (5,10) cell.
    // The clear spare at (6,13) permits standalone validation but is
    // outside the one-cell port alignment bound.
    fill_rectangle(ship, 4, 8, 2, 1);
    fill_rectangle(ship, 4, 9, 1, 2);
    add_module(ship, "airlock", 6, 13, 1);

    auto data = orthogonal_rules(active, schema).data();
    data["validation"]["checks"]["invalid_blueprint"]["severity"] = "warning";
    data["validation"]["checks"]["blocked_approach"]["severity"] = "warning";
    const auto ordinary = load_rules(data.dump(), schema);
    require(ordinary.ok(), "The ordinary clearance and overlap warnings load");
    for (auto &part : data["parts"])
      if (part.at("id") == "airlock")
        part["clearApproach"] = false;
    const auto relaxed = load_rules(data.dump(), schema);
    require(relaxed.ok(), "The part-level clearance exemption loads");

    const auto standalone = validate(ship.dump(), *relaxed.value, schema);
    require(standalone.at("pass") == true &&
                count(standalone, "module_overlap") == 55 &&
                !has_issue(standalone, "blocked_approach"),
            "The visitor has overlap warnings, but no ordinary clearance "
            "finding");

    DockOptions no_matching;
    no_matching.matchingAirlock = false;
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    for (int pairs : {3, 4}) {
      if (pairs == 4) {
        add_module(station, "microReactor", 8, 7);
        add_module(station, "microReactor", 8, 7);
      }
      const auto overlaps = 121 + pairs;
      const auto control =
          dock_at_port(station, ship, *relaxed.value, schema, no_matching);
      // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
      require(control.at("pass") == true &&
                  control.at("data").at("checks").at("c").at("status") ==
                      "DISABLED" &&
                  count(control, "module_overlap") == std::size_t(overlaps) &&
                  count(control, "pending_F20") == 0 &&
                  count(control, "pending_performance") == 2 &&
                  control.at("issues").size() == std::size_t(overlaps + 2),
              "Ordinary warnings and the two import advisories fit below "
              "the cap");

      const auto report = dock_at_port(station, ship, *relaxed.value, schema);
      if (pairs == 3) {
        // Exactly 127 warnings fit. The new finding uses the same budget
        // whether it comes from ordinary validation or port-only
        // inspection.
        for (const auto &candidate :
             {report, dock_at_port(station, ship, *ordinary.value, schema)}) {
          const auto &checks = candidate.at("data").at("checks");
          require(candidate.at("pass") == true &&
                      candidate.at("data").at("pending") == false &&
                      checks.at("a").at("status") == "PASS" &&
                      checks.at("c").at("status") == "PASS" &&
                      checks.at("c").at("details").at("alignedAirlockCount") ==
                          1 &&
                      candidate.at("issues").size() == 127 &&
                      // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
                      count(candidate, "module_overlap") == 124 &&
                      count(candidate, "blocked_approach") == 1 &&
                      !has_issue(candidate, "issues_truncated"),
                  "The 127th warning must fit without duplicating ordinary "
                  "clearance");
          const auto &issues = candidate.at("issues");
          const auto blocked =
              std::find_if(issues.begin(), issues.end(), [](const Json &item) {
                return item.at("code") == "blocked_approach";
              });
          require(blocked->at("severity") == "warning" &&
                      blocked->at("path") ==
                          "/visitor/blueprint/decks/0/modules/3" &&
                      blocked->at("details") ==
                          Json{{"deck", 0},
                               {"moduleId", 4},
                               {"rule", "/validation/checks/blocked_approach"}},
                  "The retained warning identifies the uniquely aligned "
                  "airlock");
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          require(checks.at("a").at("details").at("structuralIssues").size() ==
                      125,
                  "The nested structural list also retains exactly one "
                  "clearance warning");
        }
      } else {
        // With one more ordinary overlap, including the supplemental
        // warning exceeds the shared cap. Warning-only inputs now fail.
        terminal_marker(report, "dock");
        // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
        require(report.at("issues").size() == 128 &&
                    count(report, "pending_F20") == 0 &&
                    count(report, "pending_performance") == 2,
                "Truncation preserves the shared budget and import advisories");
        for (const auto &item : report.at("issues"))
          if (item.at("code") != "issues_truncated")
            require(item.at("severity") == "warning",
                    "Only the resource marker turns warning-only docking "
                    "into failure");

        DockOptions no_structure;
        no_structure.structural = false;
        const auto disabled =
            dock_at_port(station, ship, *relaxed.value, schema, no_structure);
        require(disabled.at("pass") == true &&
                    disabled.at("data").at("checks").at("a").at("status") ==
                        "DISABLED" &&
                    disabled.at("data").at("checks").at("c").at("status") ==
                        "PASS" &&
                    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
                    disabled.at("issues").size() == 2,
                "Disabling structural prevents the supplemental warning, "
                "not alignment");
      }
    }
    // The temporary structural list has its own 127-diagnostic boundary
    // even when (a) is disabled and only the import advisories are public.
    // Two further disjoint reactor pairs bring 125 ordinary findings to
    // exactly 127; none alters the visitor's alignment or blocked approach.
    // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
    // Setup moved: the earlier loop now ends at 125 rather than 124.
    for (int x : {4, 6}) {
      add_module(station, "microReactor", x, 9);
      add_module(station, "microReactor", x, 9);
    }
    for (int total : {127, 128}) {
      if (total == 128) {
        add_module(station, "microReactor", 8, 9);
        add_module(station, "microReactor", 8, 9);
      }
      const auto host_validation = validate(station.dump(), *relaxed.value, schema);
      require(host_validation.at("pass") == true &&
                  count(host_validation, "module_overlap") ==
                      std::size_t(total - 55),
              "Each design remains independently below the structural cap");
      for (bool matching : {false, true}) {
        DockOptions options;
        options.structural = false;
        options.matchingAirlock = matching;
        const auto report =
            dock_at_port(station, ship, *relaxed.value, schema, options);
        if (total == 127) {
          const auto &checks = report.at("data").at("checks");
          const auto &ordinary_issues =
              checks.at("a").at("details").at("structuralIssues");
          require(report.at("pass") == true &&
                      report.at("data").at("pending") == false &&
                      checks.at("a").at("status") == "DISABLED" &&
                      checks.at("c").at("status") ==
                          (matching ? "PASS" : "DISABLED") &&
                      checks.at("c").at("details").at("alignedAirlockCount") == 1 &&
                      ordinary_issues.size() == 127 &&
                      std::all_of(ordinary_issues.begin(), ordinary_issues.end(),
                                  [](const Json &item) {
                                    return item.at("code") == "module_overlap" &&
                                           item.at("severity") == "warning";
                                  }) &&
                      // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
                      report.at("issues").size() == 2,
                  "A disabled structural check must not spend a diagnostic "
                  "slot on supplemental clearance, even at its exact cap");
        } else {
          terminal_marker(report, "dock");
          // C6: changed because #78 (Luna decision 2026-11-23) reports undefined stats as "n/a" with stat_unavailable
          require(report.at("issues").size() == 3 &&
                      count(report, "module_overlap") == 0 &&
                      count(report, "pending_F20") == 0 &&
                      count(report, "pending_performance") == 2,
                  "A genuine structural overflow remains terminal regardless "
                  "of the matching and structural switches");
        }
      }
    }
  });

  return suite.finish();
}
