#include "holds_test_support.hpp"

#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/render.hpp>
#include <vector>

namespace {
using namespace holds_test;

constexpr int hold_work_limit = 1'000'000;
constexpr int reactor_x = 12;
constexpr int reactor_y = 4;
constexpr int reactor_width = 50;
constexpr int reactor_height = 26;
constexpr int grid_width = reactor_x + reactor_width;
constexpr int grid_height = reactor_y + reactor_height;
constexpr int lower_floors = 10 * 10 + reactor_width * reactor_height;
constexpr int upper_floors = 6 + 9 + 3;
constexpr int shared_labels = lower_floors + upper_floors;

// Each distinct record costs one record, two deck visits, both route scans,
// the upper floor scan, three comparisons per module, and two ladder checks.
constexpr int rectangle_work(int upper, int modules) {
  return 1 + 2 + lower_floors + 2 * upper + 3 * modules + 2;
}

Json hold_work_volume(const Json &opening) {
  auto design = volume(2, 10, 6, opening);
  // The lower hull pays for route scans, but the reactor's footprint leaves
  // only the original 10x10 room walkable. The upper ladder aisle provides
  // access to every hold without filling the rest of the deck.
  auto &reactor = design["decks"][0]["modules"][1];
  reactor["type"] = "reactor";
  reactor["x"] = reactor_x;
  reactor["y"] = reactor_y;
  fill(design, 0, reactor_x, reactor_y, reactor_width, reactor_height);

  design["decks"][1]["floors"] = Json::object();
  fill(design, 1, 10, 6, 6, 1);
  fill(design, 1, 15, 7, 1, 9);
  fill(design, 1, 16, 13, 1, 3);
  return design;
}

Json hold_work_records() {
  // Every rectangle touches the ladder aisle and contains the opening at
  // (14,12) and the separate upper cargo footprint at (15,13) through (16,15).
  auto records = Json::array();
  for (int y = 8; y <= 12; ++y)
    for (int x = 8; x <= 10; ++x)
      for (int right = 17; right <= 27; ++right)
        for (int bottom = 16; bottom <= 20; ++bottom)
          records.push_back(hold(0, 1, x, y, right - x, bottom - y));
  return records;
}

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
  auto rule_data = rules(schema).data();
  rule_data["grid"] = {{"w", grid_width}, {"h", grid_height}};
  for (auto &part : rule_data.at("parts")) {
    if (part.at("id") == "reactor") {
      part["w"] = reactor_width;
      part["h"] = reactor_height;
    }
  }
  const auto fixture_rules = load_rules(rule_data.dump(), schema);
  require(fixture_rules.ok(), "The hold-work fixture rules must load");
  const auto &active = *fixture_rules.value;
  const auto records = hold_work_records();
  const auto &opening = records.at(0);
  const auto fixture = hold_work_volume(opening);
  Suite suite;
  suite.run("hold work reuses repeated records and bounds distinct geometry", [&] {
    auto design = fixture;
    const auto port = add_module(design, "dockingPort", 6, 10);

    design["holds"] = std::vector<Json>(2048, opening);
    accepted(design, active, schema);

    constexpr int distinct_work = rectangle_work(upper_floors, 7);
    static_assert(2048 * distinct_work > hold_work_limit);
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
        part["carrier"]["maxWidthM"] = (grid_width - 2) * 2;
        part["carrier"]["maxLengthM"] = (grid_height - 2) * 2;
      }
    }
    const auto policy = load_rules(rule_data.dump(), schema);
    require(policy.ok(), "The carrier envelope must admit the full fixture");

    auto host = fixture;
    add_module(host, "shuttleDock", 4, 6);
    auto child = fixture;
    child["buildType"] = "ship";
    add_module(child, "microEngine", 6, 10);
    constexpr int per_rectangle = rectangle_work(upper_floors, 7);
    constexpr int rectangles_per_ship = (hold_work_limit - 2 * shared_labels) /
                                        (2 * per_rectangle);
    constexpr int repeats = hold_work_limit -
                            2 * (shared_labels + rectangles_per_ship * per_rectangle);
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
    auto design = fixture;
    add_module(design, "dockingPort", 6, 10);
    const auto id = design.at("nextId").get<int>();
    design["nextId"] = id + 1;
    design["decks"][1]["modules"].push_back(
        {{"id", id}, {"type", "cargo"}, {"x", 15}, {"y", 13}, {"r", 0}});
    design["decks"][1]["floors"].erase("16,15");

    constexpr int labels = lower_floors + upper_floors - 1;
    // Every rectangle contains the unsupported 2-by-3 part and the separate
    // open column. The footprint scan pays for the five additional cells.
    constexpr int per_rectangle = rectangle_work(upper_floors - 1, 8) + 5;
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
