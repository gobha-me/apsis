#include "holds_test_support.hpp"

#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/render.hpp>
#include <vector>

namespace {
using namespace holds_test;

Json wide_hold_volume() {
  auto design = volume(2, 7, 6, hold(0, 1, 5, 6, 12, 12));
  for (int deck : {0, 1})
    fill(design, deck, 2, 2, 24, 22);
  design["decks"][1]["floors"].erase("14,12");
  return design;
}

Json wide_hold_records() {
  // Every rectangle contains the opening at (14,12).
  auto records = Json::array();
  for (int y = 6; y <= 12; ++y)
    for (int x = 5; x <= 14; ++x)
      for (int right = 17; right <= 21; ++right)
        for (int bottom = 18; bottom <= 19; ++bottom)
          records.push_back(hold(0, 1, x, y, right - x, bottom - y));
  return records;
}

constexpr int hold_work_limit = 1'000'000;

void limited(const Json &report, std::string_view path) {
  require(report.at("status") == "FAIL" && report.at("pass") == false &&
              report.at("data").is_null(),
          "Hold work exhaustion must return a terminal public failure");
  require(finding(report, "structure_resource_limit", path)
                  .at("details").at("limit") == hold_work_limit,
          "The diagnostic must expose the structural work limit");
}

} // namespace

int main() {
  const auto schema = schemas();
  const auto active = rules(schema);
  Suite suite;
  suite.run("hold work reuses repeated records and bounds distinct geometry", [&] {
    auto design = wide_hold_volume();
    const auto opening = design.at("holds").at(0);
    const auto port = add_module(design, "dockingPort", 6, 22);

    design["holds"] = std::vector<Json>(2048, opening);
    accepted(design, active, schema);

    const auto records = wide_hold_records();
    // On this fixture, both decks are labelled once. Each distinct record
    // adds two deck visits, both route scans, the upper floor scan, three
    // comparisons per module, and two aligned ladder checks. Every record
    // also costs one unit, including each repeat used to reach equality.
    constexpr int shared_labels = 528 + 527;
    constexpr int distinct_work = 1 + 2 + (528 + 527) + 527 + 3 * 7 + 2;
    constexpr int distinct_records = (hold_work_limit - shared_labels) / distinct_work;
    constexpr int repeated_records = (hold_work_limit - shared_labels) % distinct_work;
    design["holds"] = Json(records.begin(), records.begin() + distinct_records);
    for (int i = 0; i < repeated_records; ++i)
      design["holds"].push_back(opening);
    accepted(design, active, schema);

    auto ship = design;
    ship["buildType"] = "ship";
    // Replacing the port with an engine keeps the module count and hold work equal.
    ship["decks"][0]["modules"].back()["type"] = "microEngine";
    const auto exact_host = design.dump();
    DockOptions docking;
    docking.matchingAirlock = false;
    const auto both_at_limit = dock(exact_host, 0, port, ship.dump(), active, schema, docking);
    require(both_at_limit.at("pass") == true &&
                both_at_limit.at("data").at("checks").at("a").at("status") == "PASS",
            "The host and visitor can each use their full structural work budget");

    ship["holds"].push_back(opening);
    docking.structural = false;
    limited(dock(exact_host, 0, port, ship.dump(), active, schema, docking),
            "/visitor/blueprint/holds");

    design["holds"].push_back(opening);
    const auto source = design.dump();
    limited(validate(source, active, schema), "/blueprint/holds");
    limited(perf(source, active, schema), "/blueprint/holds");
    DockOptions options;
    options.structural = false;
    limited(dock(source, 0, port, visitor().dump(), active, schema, options),
            "/host/blueprint/holds");
    const auto rendered = render(source, active, schema);
    limited(rendered.envelope, "/blueprint/holds");
    require(rendered.artifacts.empty(),
            "the renderer must emit no artifacts after work exhaustion");
  });
  suite.run("carrier and carried craft share one exact hold-work budget", [&] {
    auto rule_data = active.data();
    for (auto &part : rule_data.at("parts")) {
      if (part.at("id") == "shuttleDock") {
        part["carrier"]["maxWidthM"] = 48;
        part["carrier"]["maxLengthM"] = 44;
      }
    }
    const auto policy = load_rules(rule_data.dump(), schema);
    require(policy.ok(), "The carrier envelope must admit the full fixture");

    auto host = wide_hold_volume();
    add_module(host, "shuttleDock", 14, 18);
    auto child = wide_hold_volume();
    child["buildType"] = "ship";
    add_module(child, "microEngine", 9, 22);
    const auto records = wide_hold_records();
    constexpr int labels_per_ship = 528 + 527;
    constexpr int per_rectangle = 1 + 2 + 528 + 2 * 527 + 3 * 7 + 2;
    constexpr int rectangles_per_ship = (hold_work_limit - 2 * labels_per_ship) /
                                        (2 * per_rectangle);
    constexpr int repeats = hold_work_limit -
                            2 * (labels_per_ship + rectangles_per_ship * per_rectangle);
    host["holds"] = Json(records.begin(), records.begin() + rectangles_per_ship);
    child["holds"] = host.at("holds");
    for (int i = 0; i < repeats; ++i)
      child["holds"].push_back(records.at(0));

    accepted(host, *policy.value, schema);
    auto &berth = host["decks"][0]["modules"].back();
    berth["craft"] = child;
    accepted(host, *policy.value, schema);

    child["holds"].push_back(records.at(0));
    accepted(child, *policy.value, schema);
    berth["craft"] = child;
    const auto source = host.dump();
    constexpr auto path = "/blueprint/decks/0/modules/5/craft/holds";
    limited(validate(source, *policy.value, schema), path);
    limited(perf(source, *policy.value, schema), path);
    const auto rendered = render(source, *policy.value, schema);
    limited(rendered.envelope, path);
    require(rendered.artifacts.empty(), "Nested exhaustion yields no artifacts");
  });
  suite.run("unsupported upper footprint cells count toward the hold-work limit", [&] {
    auto design = wide_hold_volume();
    add_module(design, "dockingPort", 6, 22);
    const auto id = design.at("nextId").get<int>();
    design["nextId"] = id + 1;
    design["decks"][1]["modules"].push_back(
        {{"id", id}, {"type", "cargo"}, {"x", 15}, {"y", 13}, {"r", 0}});
    design["decks"][1]["floors"].erase("16,15");

    const auto records = wide_hold_records();
    constexpr int labels = 528 + 526;
    // Every rectangle contains the unsupported 2-by-3 part and the separate
    // open column. The footprint scan pays for the five additional cells.
    constexpr int per_rectangle = 1 + 2 + 528 + 2 * 526 + 3 * 8 + 2 + 5;
    constexpr int distinct = (hold_work_limit - labels) / per_rectangle;
    constexpr int repeats = (hold_work_limit - labels) % per_rectangle;
    design["holds"] = Json(records.begin(), records.begin() + distinct);
    for (int i = 0; i < repeats; ++i)
      design["holds"].push_back(records.at(0));

    const auto at_limit = validate(design.dump(), active, schema);
    require(at_limit.at("pass") == false && at_limit.at("data").is_object() &&
                !has_issue(at_limit, "structure_resource_limit") &&
                !has_issue(at_limit, "hold_open_column"),
            "At equality, the unsupported part leaves inspectable validation data and an open column");
    finding(at_limit, "missing_floor", "/blueprint/decks/1/modules/1");

    design["holds"].push_back(records.at(0));
    limited(validate(design.dump(), active, schema), "/blueprint/holds");
  });
  return suite.finish();
}
