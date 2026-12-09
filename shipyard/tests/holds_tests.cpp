#include "dock_test_support.hpp"

#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/render.hpp>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

namespace {
using namespace dock_test;

Json hold(int first = 0, int last = 2, int x = 8, int y = 5, int w = 3, int h = 4) {
  return {{"x", x}, {"y", y}, {"w", w}, {"h", h},
          {"firstDeck", first}, {"lastDeck", last}};
}

Json volume(int count = 3, int ladder_x = 7, int ladder_y = 6,
            Json record = hold()) {
  auto design = base("station");
  const auto floors = design.at("decks")[0].at("floors");
  for (int d = 1; d < count; ++d)
    design["decks"].push_back({{"name", "Deck " + std::to_string(d + 1)},
                               {"floors", floors}, {"modules", Json::array()}});
  for (int d = 0; d < count; ++d) {
    const auto id = design.at("nextId").get<int>();
    design["decks"][d]["modules"].push_back(
        {{"id", id}, {"type", "ladder"}, {"x", ladder_x}, {"y", ladder_y}, {"r", 0}});
    design["nextId"] = id + 1;
    if (d > 0)
      design["decks"][d]["floors"].erase(
          std::to_string(record.at("x").get<int>() + 1) + "," +
          std::to_string(record.at("y").get<int>() + 1));
  }
  design["holds"] = Json::array({record});
  return design;
}

const Json &finding(const Json &report, std::string_view code, std::string_view path) {
  for (const auto &item : report.at("issues"))
    if (item.at("code") == code && item.at("path") == path) {
      require(item.at("severity") == "error" && !item.at("message").get<std::string>().empty(),
              "Hold failures retain readable structured errors");
      return item;
    }
  throw std::runtime_error("Missing " + std::string(code) + " at " + std::string(path) + ": " + report.dump());
}

void accepted(const Json &input, const RulesSnapshot &active, const SchemaSet &schema) {
  const auto result = validate(input.dump(), active, schema);
  require(result.at("pass") == true, "Real hold design must validate: " + result.at("issues").dump());
  for (const auto &item : result.at("issues")) {
    const auto code = item.at("code").get<std::string>();
    require(!code.starts_with("pending_F1") && code.find("railing") == std::string::npos &&
                code.find("fall") == std::string::npos,
            "Luna, under owner delegation 2026-11-23: decided catwalks need no fall rules");
  }
  const auto &output = result.at("data").at("definition").at("blueprint");
  require(output == input, "Hold import preserves all ordinary deck names, indices, material and IDs");
}

void fill(Json &design, int deck, int x, int y, int w, int h) {
  for (int a = x; a < x + w; ++a)
    for (int b = y; b < y + h; ++b)
      design["decks"][deck]["floors"][std::to_string(a) + "," + std::to_string(b)] = true;
}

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

std::string with_raw_number(const Json &input, std::string_view token) {
  constexpr std::string_view marker = "\"__raw_number__\"";
  auto bytes = input.dump();
  const auto offset = bytes.find(marker);
  require(offset != std::string::npos &&
              bytes.find(marker, offset + marker.size()) == std::string::npos,
          "Fixture must have exactly one raw number placeholder");
  bytes.replace(offset, marker.size(), token);
  return bytes;
}
} // namespace

int main() {
  const auto schema = schemas();
  const auto active = rules(schema);
  Suite suite;
  suite.run("Luna hold spans use two through the actual full ship deck count", [&] {
    const int maximum = active.data().at("limits").at("maxDecks").get<int>();
    for (int decks = 2; decks <= maximum; ++decks)
      accepted(volume(decks, 7, 6, hold(0, decks - 1)), active, schema);
    accepted(volume(4, 7, 6, hold(1, 3)), active, schema);
  });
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
  suite.run("hold import rejects one deck, reversal and inclusive past-end spans precisely", [&] {
    for (const auto &span : {std::pair{0, 0}, std::pair{2, 1}, std::pair{0, 3}}) {
      auto design = volume();
      design["holds"][0]["firstDeck"] = span.first;
      design["holds"][0]["lastDeck"] = span.second;
      const auto result = import_definition(design.dump(), active, schema);
      require(!result.ok() && issue(result.issues, "hold_span", "/holds/0"),
              "Invalid hold span rejects in public import");
      for (const auto &item : result.issues)
        if (item.code == "hold_span")
          require(item.details == Json{{"firstDeck", span.first}, {"lastDeck", span.second},
                                       {"minimum", 2}, {"deckCount", 3}},
                  "Span diagnostics identify independently supplied endpoints and design count");
    }
  });
  suite.run("legacy v4 rules without additive holds policy retain the settled minimum two", [&] {
    auto changed = active.data();
    changed.erase("holds");
    const auto legacy = load_rules(changed.dump(), schema);
    require(legacy.ok(), "Previously valid rules snapshots stay loadable");
    accepted(volume(2, 7, 6, hold(0, 1)), *legacy.value, schema);
    auto single = volume(2, 7, 6, hold(0, 0));
    const auto report = validate(single.dump(), *legacy.value, schema);
    require(finding(report, "hold_span", "/holds/0").at("details").at("minimum") == 2,
            "Fallback is exactly Luna minimum2, with the strong span guard retained");
  });
  suite.run("the hold minimum must equal two before numeric rounding", [&] {
    auto policy = active.data();
    policy["holds"]["minDecks"] = "__raw_number__";
    for (const auto *token : {"2", "2.0", "20e-1"}) {
      const auto loaded = load_rules(with_raw_number(policy, token), schema);
      require(loaded.ok() && loaded.value->data().at("holds").at("minDecks") == 2,
              std::string("Rules must accept the exact value two as ") + token);
    }
    for (const auto *token : {"1.9999999999999999999", "2.0000000000000000001"}) {
      const auto rejected = load_rules(with_raw_number(policy, token), schema);
      require(!rejected.ok() && issue(rejected.issues, "schema_error", "/holds/minDecks"),
              std::string("Rules must reject a fractional minimum at its source path: ") + token);
    }
  });
  suite.run("hold rectangles obey exact active grid edges without overflow or schema shortcuts", [&] {
    const int width = active.data().at("grid").at("w").get<int>();
    const int height = active.data().at("grid").at("h").get<int>();
    auto design = volume();
    design["holds"][0] = hold(0, 2, width - 1, height - 1, 1, 1);
    require(import_definition(design.dump(), active, schema).ok(), "Last grid cell is inclusive");
    for (const auto &record : {hold(0, 2, width, 0, 1, 1), hold(0, 2, 0, height, 1, 1),
                              hold(0, 2, 0, 0, width + 1, 1), hold(0, 2, 0, 0, 1, height + 1)}) {
      design["holds"][0] = record;
      const auto report = validate(design.dump(), active, schema);
      const auto &item = finding(report, "hold_bounds", "/holds/0");
      require(item.at("details") == Json{{"gridWidth", width}, {"gridHeight", height}},
              "Bounds diagnostics use the active grid");
    }
    design["holds"][0] = hold();
    design["holds"][0]["w"] = 18446744073709551615ULL;
    require(!import_definition(design.dump(), active, schema).ok(), "Huge positive width never wraps into the grid");
    for (const auto &bad : {Json(0), Json::object(), Json::array({Json{{"x", 0}}})}) {
      design["holds"] = bad;
      const auto report = validate(design.dump(), active, schema);
      require(report.at("data").is_null() && has_issue(report, "schema_error"),
              "Malformed holds retain normal schema rejection");
    }
    for (const auto *field : {"x", "y", "w", "h", "firstDeck", "lastDeck"}) {
      design["holds"] = Json::array({hold()});
      design["holds"][0][field] = 0.5;
      require(!import_definition(design.dump(), active, schema).ok(), "Hold coordinates and indices are integers");
    }
  });
  suite.run("hold full-grid width and height equalities import without shrinking the volume", [&] {
    const int width = active.data().at("grid").at("w").get<int>();
    const int height = active.data().at("grid").at("h").get<int>();
    require(width == 26 && height == 24 && active.data().at("cellSizeM") == 2,
            "Bundled physical grid gives independent52m/48m exact outer boundaries");
    for (const auto &record : {hold(0, 2, 0, 5, width, 4), hold(0, 2, 8, 0, 3, height)}) {
      auto design = volume(); design["holds"][0] = record;
      const auto result = import_definition(design.dump(), active, schema);
      require(result.ok() && result.value->definition.at("blueprint").at("holds") == Json::array({record}),
              "Full active-grid width/height equality is accepted and preserved exactly");
      const auto &derived = result.value->definition.at("derived");
      require(record.at("w") == width ? derived.at("widthM") == 52 : derived.at("lengthM") == 48,
              "Each full-grid dimension reaches its independent inclusive physical extent");
      require(std::none_of(result.issues.begin(), result.issues.end(), [](const Issue &item) {
                return item.code == "hold_bounds";
              }), "Equality must not become an out-of-bounds diagnostic");
    }
  });
  suite.run("hold integer fields reject huge finite integral doubles before semantic casts", [&] {
    for (const auto *field : {"x", "y", "w", "h", "firstDeck", "lastDeck"}) {
      for (const auto &too_large : {Json(1e100), Json(9007199254740992ULL)}) {
        auto design = volume();
        design["holds"][0][field] = too_large;
        const auto result = import_definition(design.dump(), active, schema);
        require(!result.ok() && issue(result.issues, "schema_error", "/holds/0/" + std::string(field)),
                "Each new integer field rejects outside exact interoperable range at its own schema path");
        require(std::none_of(result.issues.begin(), result.issues.end(), [](const Issue &item) {
                  return item.code == "hold_bounds" || item.code == "hold_span";
                }), "Schema rejects huge integral floats before converted semantic hold checks");
      }
    }
  });
  suite.run("raw hold numbers must be mathematically integral before binary64 rounding", [&] {
    struct HoldNumber {
      const char *field;
      std::string_view integer;
      std::string_view rounded_fraction;
    };
    constexpr HoldNumber cases[] = {
        {"x", "8.000", "8.0000000000000001"},
        {"y", "500e-2", "4.99999999999999999"},
        {"w", "0.0300E+2", "0.030000000000000001E+2"},
        {"h", "400e-2", "39999999999999999999e-19"},
        {"firstDeck", "-0e-400", "1e-400"},
        {"lastDeck", "200.00e-2", "2.0000000000000001"},
    };
    const auto design = volume();
    for (const auto &[field, integer, rounded_fraction] : cases) {
      auto staged = design;
      staged["holds"][0][field] = "__raw_number__";
      const auto loaded = import_definition(with_raw_number(staged, integer), active, schema);
      require(loaded.ok() && loaded.value->definition.at("blueprint").at("holds") == design.at("holds"),
              "An alternate spelling of an exact hold integer preserves its value: " + std::string(field));

      const auto rejected = import_definition(with_raw_number(staged, rounded_fraction), active, schema);
      require(!rejected.ok() && issue(rejected.issues, "schema_error", "/holds/0/" + std::string(field)),
              "A fractional token that rounds to the same value must be rejected at the field: " + std::string(field));
    }

    // Load fractions keep their existing numeric policy, including values
    // close enough to one to round to it in binary64.
    auto staged = design;
    staged["loads"]["cargo"] = "__raw_number__";
    const auto report = validate(with_raw_number(staged, "0.99999999999999999"), active, schema);
    require(report.at("pass") == true &&
                report.at("data").at("definition").at("blueprint").at("loads").at("cargo") == 1,
            "The hold integer check must leave valid non-hold fractions alone");
  });
  suite.run("rounded hold fraction keeps its wrapped carried path in public operations", [&] {
    auto child = volume();
    child["buildType"] = "ship";
    child["holds"] = std::vector<Json>(8, hold());
    child["holds"][1]["lastDeck"] = "__raw_number__";
    auto carrier = station();
    add_module(carrier, "shuttleDock", 12, 5);
    carrier["decks"][0]["modules"].back()["craft"] = std::move(child);
    const Json wrapped = {{"schema", "apsis-ship-definition-v4"}, {"blueprint", carrier},
                          {"rulesVersion", 4}, {"rulesSha256", active.sha256()}, {"rules", active.data()},
                          {"derived", Json::object()}, {"validation", nullptr}};
    const auto bytes = with_raw_number(wrapped, "1.99999999999999999999");
    const std::string path = "/blueprint/decks/0/modules/5/craft/holds/1/lastDeck";
    const auto check_rejection = [&](const Json &report, const std::string &source_path) {
      require(report.at("status") == "FAIL" && report.at("pass") == false && report.at("data").is_null(),
              "A rounded hold fraction must fail before producing operation data");
      finding(report, "schema_error", source_path);
    };
    check_rejection(validate(bytes, active, schema), path);
    check_rejection(perf(bytes, active, schema), path);
    check_rejection(dock(bytes, 0, 5, visitor().dump(), active, schema), "/host" + path);
    const auto rendered = render(bytes, active, schema);
    check_rejection(rendered.envelope, path);
    require(rendered.artifacts.empty(), "Invalid hold input must yield no render artifacts");
  });
  suite.run("declared hold volume contributes exact bounds while all material totals stay unchanged", [&] {
    auto sparse = blank();
    sparse["decks"].push_back(sparse["decks"][0]);
    sparse["holds"] = Json::array({hold(0, 1, 20, 15, 6, 9)});
    const auto empty_volume = import_definition(sparse.dump(), active, schema);
    require(empty_volume.ok(), "Material-free declared volume remains an inspectable import");
    const auto &zero = empty_volume.value->definition.at("derived");
    require(zero.at("widthM") == 12 && zero.at("lengthM") == 18 &&
                zero.at("floorCount") == 0 && zero.at("areaM2") == 0 &&
                zero.at("cost") == 0 && zero.at("dryMass") == 0,
            "A6x9-cell hold supplies12x18m bounds with no synthetic material");
    auto design = volume();
    const auto baseline = import_definition(design.dump(), active, schema);
    require(baseline.ok(), "Ordinary hold source imports before bbox extension");
    struct Bounds { int x, y, w, h, width, length; };
    for (const auto b : {Bounds{0, 5, 11, 4, 24, 20}, Bounds{8, 0, 3, 11, 20, 24},
                         Bounds{8, 5, 12, 4, 36, 20}, Bounds{8, 5, 3, 15, 20, 36},
                         Bounds{0, 0, 20, 20, 40, 40}}) {
      design["holds"][0] = hold(0, 2, b.x, b.y, b.w, b.h);
      const auto imported = import_definition(design.dump(), active, schema);
      require(imported.ok(), "Declared rectangle inside grid imports");
      auto actual = imported.value->definition.at("derived");
      auto original = baseline.value->definition.at("derived");
      require(actual.at("widthM") == b.width && actual.at("lengthM") == b.length,
              "All four bbox extrema use declared volume and actual floors, including inclusive end cells");
      actual.erase("widthM"); actual.erase("lengthM");
      original.erase("widthM"); original.erase("lengthM");
      require(actual == original,
              "Every material/capacity/cost/mass/area total remains exactly equal when only empty volume bounds grow");
    }
    auto rule_data = active.data();
    for (auto &part : rule_data["parts"]) if (part.at("id") == "stationHangar") {
      part["docking"]["maxWidthM"] = 20;
      part["docking"]["maxLengthM"] = 20;
    }
    const auto loaded = load_rules(rule_data.dump(), schema);
    require(loaded.ok(), "Active exact20x20 hangar envelope loads through public API");
    const auto host = read("fixtures/v3/apsis-wayfarer-anchorage-definition-v3.json");
    DockOptions options; options.structural = false; options.portReachability = false;
    options.matchingAirlock = false; options.approachClearance = false;
    auto ship = volume(2, 7, 6, hold(0, 1)); ship["buildType"] = "ship";
    const auto fits = dock(host, 1, 15, ship.dump(), *loaded.value, schema, options);
    require(fits.at("pass") == true && fits.at("data").at("hangar").at("widthLengthFit") == true,
            "Actual20x20m material envelope is an inclusive positive docking control");
    ship["holds"][0] = hold(0, 1, 0, 0, 20, 20);
    const auto too_wide = dock(host, 1, 15, ship.dump(), *loaded.value, schema, options);
    const auto &hangar = too_wide.at("data").at("hangar");
    require(too_wide.at("pass") == false && hangar.at("visitorWidthM") == 40 &&
                hangar.at("visitorLengthM") == 40 && hangar.at("widthLengthFit") == false &&
                has_issue(too_wide, "dock_hangar_size_limit"),
            "Declared empty hold volume participates in the real public hangar envelope rejection");
  });
  suite.run("all hold records are imported and structurally checked at their exact second index", [&] {
    const auto control = volume();
    accepted(control, active, schema);
    for (const auto &bad : {hold(0, 2, 26, 5, 1, 4), hold(0, 0)}) {
      auto design = control;
      design["holds"].push_back(bad);
      const auto result = import_definition(design.dump(), active, schema);
      const auto code = bad.at("x") == 26 ? "hold_bounds" : "hold_span";
      require(!result.ok() && issue(result.issues, code, "/holds/1"),
              "A valid first hold cannot hide the second record importer bounds/span failure");
      require(std::none_of(result.issues.begin(), result.issues.end(), [](const Issue &item) {
                return (item.code == "hold_bounds" || item.code == "hold_span") && item.path == "/holds/0";
              }), "The valid first declaration retains its independent identity");
    }
    auto structural = control;
    // The middle deck covers this corner and the top deck has no route to it.
    auto &top_floors = structural["decks"][2]["floors"];
    for (const auto *cell : {"2,9", "3,9", "2,10", "3,10", "4,10", "2,11", "3,11", "4,11"})
      top_floors.erase(cell);
    accepted(structural, active, schema);
    structural["holds"].push_back(hold(0, 2, 2, 10, 2, 2));
    require(import_definition(structural.dump(), active, schema).ok(),
            "Second hold is a well-shaped declaration requiring real structural inspection");
    const auto checked = validate(structural.dump(), active, schema);
    require(checked.at("pass") == false && !checked.at("data").is_null(),
            "Second structural hold failure retains inspectable validation data");
    finding(checked, "hold_access", "/blueprint/holds/1");
    finding(checked, "hold_open_column", "/blueprint/holds/1");
    require(!has_issue(checked, "hold_access", "/blueprint/holds/0") &&
                !has_issue(checked, "hold_open_column", "/blueprint/holds/0"),
            "The later findings must belong only to the second declaration");
  });
  suite.run("partial mezzanines need a single common full-height open column", [&] {
    accepted(volume(), active, schema);
    auto blocked = volume();
    blocked["decks"][1]["floors"]["9,6"] = true;
    blocked["holds"].push_back(hold());
    const auto report = validate(blocked.dump(), active, schema);
    const auto &item = finding(report, "hold_open_column", "/blueprint/holds/0");
    require(item.at("details").at("firstDeck") == 0 && item.at("details").at("lastDeck") == 2,
            "A completely covered intermediate plane blocks the whole declared span");
    require(finding(report, "hold_open_column", "/blueprint/holds/1").at("details") ==
                item.at("details"),
            "Reusing a geometry check must retain findings at each record path");
    auto staggered = volume();
    staggered["decks"][2]["floors"]["9,6"] = true;
    staggered["decks"][2]["floors"].erase("10,6");
    finding(validate(staggered.dump(), active, schema), "hold_open_column", "/blueprint/holds/0");
    auto open_bottom = volume();
    open_bottom["decks"][0]["floors"].erase("9,6");
    accepted(open_bottom, active, schema);
  });
  suite.run("a rotated part can occupy the last open hold column without a floor", [&] {
    auto design = volume(4, 7, 6, hold(1, 3));
    for (int deck : {1, 2, 3})
      design["decks"][deck]["floors"]["9,6"] = true;
    for (int deck : {2, 3})
      design["decks"][deck]["floors"].erase("10,6");

    const auto id = design.at("nextId").get<int>();
    design["nextId"] = id + 1;
    auto &upper_modules = design["decks"][2]["modules"];
    upper_modules.push_back({{"id", id}, {"type", "cargo"}, {"x", 8}, {"y", 6}, {"r", 0}});
    // The catalogue's 2-by-3 cargo part leaves (10,6) clear until it is turned.
    accepted(design, active, schema);

    upper_modules.back()["r"] = 1;
    const auto blocked = validate(design.dump(), active, schema);
    const auto &open_column = finding(blocked, "hold_open_column", "/blueprint/holds/0");
    require(blocked.at("pass") == false &&
                open_column.at("details") ==
                    Json{{"firstDeck", 1},
                         {"lastDeck", 3},
                         {"rule", "/validation/checks/invalid_blueprint"}} &&
                !has_issue(blocked, "hold_access"),
            "Rotated cargo closes the common opening while the ladder still reaches the hold");
    finding(blocked, "missing_floor", "/blueprint/decks/2/modules/1");

    design["decks"][1]["modules"].push_back(upper_modules.back());
    upper_modules.erase(upper_modules.end() - 1);
    design["decks"][1]["floors"].erase("10,6");
    const auto at_bottom = validate(design.dump(), active, schema);
    finding(at_bottom, "missing_floor", "/blueprint/decks/1/modules/1");
    require(!has_issue(at_bottom, "hold_open_column"),
            "The same unsupported part on the first spanned deck leaves the column above it open");
  });
  suite.run("equal hold footprints on disjoint spans check their own floor planes", [&] {
    const auto lower = hold(0, 1);
    const auto upper = hold(2, 3);
    auto design = volume(4, 7, 6, upper);
    design["decks"][2]["floors"]["9,6"] = true;
    design["holds"] = Json::array({lower, upper});
    accepted(design, active, schema);

    design["decks"][1]["floors"]["9,6"] = true;
    for (const bool lower_first : {true, false}) {
      design["holds"] = lower_first ? Json::array({lower, upper}) : Json::array({upper, lower});
      const auto report = validate(design.dump(), active, schema);
      const auto *lower_path = lower_first ? "/blueprint/holds/0" : "/blueprint/holds/1";
      const auto *upper_path = lower_first ? "/blueprint/holds/1" : "/blueprint/holds/0";
      const auto &details = finding(report, "hold_open_column", lower_path).at("details");
      require(report.at("pass") == false && details.at("firstDeck") == 0 &&
                  details.at("lastDeck") == 1 && !has_issue(report, "hold_open_column", upper_path),
              "Closing the lower hold's interior plane must leave the upper hold's opening valid");
    }
  });
  suite.run("ladder chain must include first, middle and last deck", [&] {
    for (int missing : {0, 1, 2}) {
      auto design = volume();
      auto &modules = design["decks"][missing]["modules"];
      modules.erase(std::remove_if(modules.begin(), modules.end(), [](const Json &m) {
        return m.at("type") == "ladder";
      }), modules.end());
      finding(validate(design.dump(), active, schema), "hold_access", "/blueprint/holds/0");
    }
    auto split = volume(4, 7, 6, hold(0, 3));
    for (int d : {2, 3}) split["decks"][d]["modules"][0]["y"] = 7;
    finding(validate(split.dump(), active, schema), "hold_access", "/blueprint/holds/0");
  });
  suite.run("hold access needs a cardinal route around an occupied floor", [&] {
    accepted(volume(), active, schema);
    accepted(volume(3, 8, 5), active, schema);
    accepted(volume(3, 5, 6), active, schema); // Several cells from the hold.
    accepted(volume(3, 6, 4), active, schema); // Offset on both axes.

    for (const auto &anchor : {std::pair{9, 7}, std::pair{7, 5}, std::pair{11, 6},
                               std::pair{8, 4}, std::pair{9, 9}}) {
      auto sparse = volume(3, anchor.first, anchor.second);
      const auto cell = std::to_string(anchor.first) + "," + std::to_string(anchor.second);
      for (int d : {1, 2})
        sparse["decks"][d]["floors"] = {{cell, true}};
      accepted(sparse, active, schema);
    }

    auto catwalk = volume(3, 5, 7);
    auto &middle_deck = catwalk["decks"][1];
    middle_deck["floors"] = {{"5,6", true}, {"6,6", true}, {"7,6", true},
                              {"5,7", true}, {"6,7", true}};
    accepted(catwalk, active, schema);
    const auto seats = catwalk.at("nextId").get<int>();
    catwalk["nextId"] = seats + 1;
    middle_deck["modules"].push_back(
        {{"id", seats}, {"type", "shuttleSeats"}, {"x", 6}, {"y", 6}, {"r", 0}});
    const auto blocked = validate(catwalk.dump(), active, schema);
    finding(blocked, "hold_access", "/blueprint/holds/0");
    require(blocked.at("pass") == false && !has_issue(blocked, "disconnected_hull"),
            "A diagonal step past the seats cannot connect the walkways even on a connected hull");
    middle_deck["floors"]["7,7"] = true;
    accepted(catwalk, active, schema);

    auto bottom_route = volume(3, 13, 6);
    for (int d : {0, 1, 2}) fill(bottom_route, d, 12, 6, 2, 1);
    accepted(bottom_route, active, schema);
    add_module(bottom_route, "shuttleSeats", 12, 6);
    finding(validate(bottom_route.dump(), active, schema), "hold_access", "/blueprint/holds/0");

    auto missing_floor = volume();
    missing_floor["decks"][1]["floors"].erase("7,6");
    const auto report = validate(missing_floor.dump(), active, schema);
    require(report.at("pass") == false && has_issue(report, "missing_floor"),
            "Declaring volume must not synthesize ladder support material");
    auto isolated = volume();
    isolated["decks"][1]["floors"] = {{"7,6", true}};
    isolated["decks"][2]["floors"] = {{"7,6", true}, {"9,8", true}};
    const auto unreachable = validate(isolated.dump(), active, schema);
    require(unreachable.at("pass") == false && has_issue(unreachable, "disconnected_hull"),
            "Empty volume does not bridge an isolated catwalk cell");
  });
  suite.run("one aligned ladder chain must serve every hold deck", [&] {
    auto design = volume(3, 5, 6);
    fill(design, 0, 12, 6, 1, 1);
    add_module(design, "ladder", 12, 6);
    for (int deck : {1, 2}) {
      design["decks"][deck]["floors"] = Json::object();
      fill(design, deck, 5, 6, 8, 1);
      const auto ladder_id = design.at("nextId").get<int>();
      auto &modules = design["decks"][deck]["modules"];
      modules.push_back({{"id", ladder_id}, {"type", "ladder"},
                         {"x", 12}, {"y", 6}, {"r", 0}});
      // The seats block the right ladder on deck 2 and the left ladder on deck 3.
      modules.push_back({{"id", ladder_id + 1}, {"type", "shuttleSeats"},
                         {"x", deck == 1 ? 11 : 6}, {"y", 6}, {"r", 0}});
      design["nextId"] = ladder_id + 2;
    }
    auto no_hold = design;
    no_hold.erase("holds");
    accepted(no_hold, active, schema);

    const auto report = validate(design.dump(), active, schema);
    const auto &access = finding(report, "hold_access", "/blueprint/holds/0");
    require(report.at("pass") == false && access.at("details").at("firstDeck") == 0 &&
                access.at("details").at("lastDeck") == 2 && !has_issue(report, "hold_open_column"),
            "Complementary routes on different ladders do not give any one chain full access");

    auto &middle_modules = design["decks"][1]["modules"];
    middle_modules.erase(middle_modules.end() - 1);
    accepted(design, active, schema);
  });
  suite.run("hold metadata adds no material while actual ladders retain catalogue cost and mass", [&] {
    const auto design = volume();
    auto without = design;
    without.erase("holds");
    const auto with = import_definition(design.dump(), active, schema);
    const auto plain = import_definition(without.dump(), active, schema);
    require(with.ok() && plain.ok() && with.value->definition.at("derived") == plain.value->definition.at("derived"),
            "Spatial hold metadata contributes no invented volume totals");
    for (auto &deck : without["decks"])
      deck["modules"].erase(std::remove_if(deck["modules"].begin(), deck["modules"].end(),
          [](const Json &m) { return m.at("type") == "ladder"; }), deck["modules"].end());
    const auto bare = import_definition(without.dump(), active, schema);
    require(bare.ok(), "Independent floor-and-systems source imports");
    const auto &actual = with.value->definition.at("derived");
    const auto &prior = bare.value->definition.at("derived");
    require(actual.at("cost").get<double>() - prior.at("cost").get<double>() == 750 &&
                std::abs(actual.at("componentMass").get<double>() - prior.at("componentMass").get<double>() - 0.6) < 1e-10,
            "Three actual catalogue ladders cost3x250 and weigh3x0.2, exactly once");
    require(actual.at("floorCount") == 298 && actual.at("cargo") == 0,
            "Independent real floor count and zero cargo-module capacity stay unchanged");
  });
  suite.run("a hold spanning upper decks is neutral to calculated cargo and mass", [&] {
    auto station = volume(4, 7, 6, hold(1, 3));
    add_module(station, "cargo", 3, 7);
    station["loads"]["cargo"] = 0.25;
    auto without_hold = station;
    without_hold.erase("holds");
    const double epsilon = active.data().at("numeric").at("epsilon").get<double>();
    for (const auto &[override, fraction] :
         {std::pair{LoadFractions{}, 0.25}, std::pair{LoadFractions{.cargo = 0.75}, 0.75},
          std::pair{LoadFractions{.cargo = 0.0}, 0.0}}) {
      const auto checked = perf(station.dump(), active, schema, override);
      const auto reference = perf(without_hold.dump(), active, schema, override);
      const auto &data = checked.at("data");
      const auto &reference_data = reference.at("data");
      require(checked.at("pass") == true && reference.at("pass") == true &&
                  data.at("structuralPass") == true && reference_data.at("structuralPass") == true,
              "Declaring a hold over the same station must preserve its successful performance report");
      const auto &definition = data.at("definition");
      auto expected_blueprint = station;
      expected_blueprint["loads"]["cargo"] = fraction;
      require(definition.at("blueprint") == expected_blueprint,
              "The calculated definition must preserve the upper-deck hold and effective cargo load");
      const auto &derived = definition.at("derived");
      const auto &performance = data.at("performance");
      require(derived == reference_data.at("definition").at("derived") &&
                  performance == reference_data.at("performance"),
              "Adding the hold must leave all derived values and scenarios equal");
      const double cargo_mass = fraction * 10;
      require(derived.at("floorCount") == 397 && derived.at("cargo") == 10 &&
                  performance.at("cargoMass") == cargo_mass &&
                  performance.at("currentMass") == derived.at("currentMass") &&
                  std::abs(derived.at("currentMass").get<double>() -
                           derived.at("dryMass").get<double>() - cargo_mass) <= epsilon,
              "Only the 397 real floors and the 10-unit cargo module contribute to these totals");
    }
  });
  suite.run("hangar touching edge is allowed; positive shared-deck overlap rejects", [&] {
    auto design = volume();
    add_module(design, "stationHangar", 11, 5);
    fill(design, 0, 11, 5, 5, 7);
    accepted(design, active, schema);
    design["holds"][0]["w"] = 4;
    finding(validate(design.dump(), active, schema), "hold_hangar_overlap", "/blueprint/holds/0");
    design["holds"][0]["firstDeck"] = 1;
    accepted(design, active, schema);
  });
  suite.run("hold geometry is required at both invalid blueprint severities", [&] {
    const auto record = hold(0, 1);
    auto sealed = volume(2, 7, 6, record);
    sealed["decks"][1]["floors"]["9,6"] = true;
    auto isolated = volume(2, 6, 6, record);
    isolated["decks"][1]["floors"] = {{"6,6", true}};
    auto hangar = volume(2, 7, 6, record);
    add_module(hangar, "stationHangar", 10, 7);
    fill(hangar, 0, 10, 7, 5, 7);

    auto rule_data = active.data();
    auto &validation = rule_data["validation"];
    validation["defaultSeverity"] = "warning";
    for (const auto *severity : {"error", "warning"}) {
      validation["checks"]["invalid_blueprint"]["severity"] = severity;
      const auto policy = load_rules(rule_data.dump(), schema);
      require(policy.ok(), "The default and the explicit shape severity are configurable");
      accepted(volume(2, 7, 6, record), *policy.value, schema);
      for (const auto &[design, code] : {std::pair{&sealed, "hold_open_column"},
                                         std::pair{&isolated, "hold_access"},
                                         std::pair{&hangar, "hold_hangar_overlap"}}) {
        const auto report = validate(design->dump(), *policy.value, schema);
        const auto &diagnostics = report.at("issues");
        const auto matches = std::count_if(diagnostics.begin(), diagnostics.end(), [&](const Json &item) {
          return item.at("code") == code && item.at("path") == "/blueprint/holds/0" &&
                 item.at("severity") == severity && !item.at("message").get<std::string>().empty() &&
                 item.at("details").at("rule") == "/validation/checks/invalid_blueprint";
        });
        const auto errors = std::count_if(diagnostics.begin(), diagnostics.end(), [](const Json &item) {
          return item.at("severity") == "error";
        });
        require(matches == 1 && errors == (std::string_view(severity) == "error" ? 1 : 0),
                std::string(code) + " must follow the explicit shape severity: " + diagnostics.dump());
        require(report.at("status") == "FAIL" && report.at("pass") == false &&
                    report.at("data").at("structuralPass") == false &&
                    report.at("data").at("definition").at("validation").at("ready") == false,
                std::string(code) + " must block structural certification at either severity");
      }
    }
  });
  suite.run("warning severity cannot certify a sealed hold in carried craft", [&] {
    auto rule_data = active.data();
    rule_data["validation"]["checks"]["invalid_blueprint"]["severity"] = "warning";
    for (auto &part : rule_data["parts"]) {
      if (part.at("id") == "shuttleDock") {
        part["carrier"]["maxWidthM"] = 20;
        part["carrier"]["maxLengthM"] = 20;
      }
    }
    const auto policy = load_rules(rule_data.dump(), schema);
    require(policy.ok(), "The active carrier envelope and diagnostic severity are configurable");

    auto child = volume(2, 7, 6, hold(0, 1));
    child["buildType"] = "ship";
    add_module(child, "microEngine", 9, 10);
    auto host = station();
    add_module(host, "shuttleDock", 12, 5);
    fill(host, 0, 12, 5, 4, 6);
    auto &carried = host["decks"][0]["modules"][5]["craft"];
    carried = child;

    DockOptions options;
    options.matchingAirlock = false;
    const auto ship = visitor();
    accepted(host, *policy.value, schema);
    require(dock_at_port(host, ship, *policy.value, schema, options).at("pass") == true,
            "The carrier and visitor can dock while the carried hold has its opening");

    carried["decks"][1]["floors"]["9,6"] = true;
    const auto require_sealed_warning = [](const Json &report, std::string_view path) {
      const auto &issues = report.at("issues");
      require(report.at("status") == "FAIL" && report.at("pass") == false &&
                  std::none_of(issues.begin(), issues.end(), [](const Json &item) {
                    return item.at("severity") == "error";
                  }),
              "The carried hold alone must prevent certification with a warning: " + issues.dump());
      require(std::count_if(issues.begin(), issues.end(), [&](const Json &item) {
                return item.at("code") == "hold_open_column" && item.at("path") == path &&
                       item.at("severity") == "warning";
              }) == 1, "The sealed hold must keep its exact carried-craft path");
    };
    const std::string path = "/blueprint/decks/0/modules/5/craft/holds/0";
    const auto checked = validate(host.dump(), *policy.value, schema);
    require_sealed_warning(checked, path);
    require(checked.at("data").at("structuralPass") == false,
            "The carried hold must block its carrier's structural validation");
    const auto docked = dock_at_port(host, ship, *policy.value, schema, options);
    require_sealed_warning(docked, "/host" + path);
    require(docked.at("data").at("checks").at("a").at("status") == "FAIL" &&
                docked.at("data").at("pending") == false,
            "With F21 disabled, the carried hold must fail the enabled docking structural check");
  });
  suite.run("hangar overlap on only the inclusive last hold deck is still forbidden", [&] {
    auto design = volume(4, 7, 6, hold(0, 2));
    const int id = design.at("nextId").get<int>();
    design["nextId"] = id + 1;
    const Json hangar = {{"id", id}, {"type", "stationHangar"}, {"x", 11}, {"y", 5}, {"r", 0}};
    design["decks"][2]["modules"].push_back(hangar);
    fill(design, 2, 11, 5, 5, 7);
    accepted(design, active, schema);
    design["holds"][0]["w"] = 4;
    const auto overlap = validate(design.dump(), active, schema);
    const auto &item = finding(overlap, "hold_hangar_overlap", "/blueprint/holds/0");
    require(overlap.at("pass") == false && item.at("details").at("deck") == 2 &&
                item.at("details").at("moduleId") == id,
            "Actual hangar overlaps the same hold only on its inclusive last deck2");
    design["decks"][2]["modules"].erase(design["decks"][2]["modules"].end() - 1);
    design["decks"][3]["modules"].push_back(hangar);
    fill(design, 3, 11, 5, 5, 7);
    accepted(design, active, schema);
  });
  suite.run("hangar collision uses actual rotated footprint", [&] {
    auto design = volume();
    const auto id = add_module(design, "stationHangar", 3, 8);
    fill(design, 0, 3, 8, 7, 7);
    ValidationOptions options; options.approachClearance = false;
    const auto unrotated = validate(design.dump(), active, schema, options);
    require(!has_issue(unrotated, "hold_hangar_overlap"), "Five-cell hangar width touches x8 hold edge");
    for (auto &m : design["decks"][0]["modules"]) if (m.at("id") == id) m["r"] = 1;
    finding(validate(design.dump(), active, schema, options), "hold_hangar_overlap", "/blueprint/holds/0");
  });
  suite.run("host hold span never consumes a hangar visitor deck allowance", [&] {
    auto host = volume(3);
    const auto id = add_module(host, "stationHangar", 11, 5);
    fill(host, 0, 11, 5, 5, 7);
    accepted(host, active, schema);
    DockOptions options; options.matchingAirlock = false;
    auto ship = visitor();
    const auto ladder = add_module(ship, "ladder", 8, 6);
    for (int d = 1; d <= 2; ++d) {
      ship["decks"].push_back({{"name", "Visitor deck " + std::to_string(d)},
        {"floors", {{"8,6", true}}}, {"modules", Json::array({{{"id", ladder + d},
          {"type", "ladder"}, {"x", 8}, {"y", 6}, {"r", 0}}})}});
      ship["nextId"] = ladder + d + 1;
      const auto report = dock(host.dump(), 0, id, ship.dump(), active, schema, options);
      const auto &hangar = report.at("data").at("hangar");
      require(hangar.at("visitorDeckCount") == d + 1 && hangar.at("maxDecks") == 2 &&
                  hangar.at("deckCountFits") == (d == 1) &&
                  has_issue(report, "dock_hangar_deck_limit") == (d == 2),
              "Only actual visitor deck count consumes the independent hangar cap");
    }
  });
  suite.run("an unobstructed cargo airlock can open directly into a hold", [&] {
    auto design = volume(3, 7, 6, hold(0, 2, 3, 7, 3, 3));
    auto &deck = design["decks"][0];
    const auto cargo_index = deck.at("modules").size();
    const auto airlock = add_module(design, "airlock", 2, 7, 3, "cargo");
    const int grid_width = active.data().at("grid").at("w").get<int>();
    for (int x = 3; x < grid_width; ++x)
      deck["floors"].erase(std::to_string(x) + ",7");
    // The original airlock at (2,5) still serves as the exterior exit.
    accepted(design, active, schema);

    const std::string path = "/blueprint/decks/0/modules/" + std::to_string(cargo_index);
    const auto blocked = [&](const Json &input) {
      const auto report = validate(input.dump(), active, schema);
      require(report.at("pass") == false &&
                  finding(report, "blocked_approach", path).at("details").at("moduleId") == airlock,
              "The obstruction must identify the interior airlock");
    };
    auto standard = design;
    standard["decks"][0]["modules"][cargo_index]["interface"] = "standard";
    blocked(standard);
    auto obstructed = design;
    obstructed["decks"][0]["floors"]["3,7"] = true;
    blocked(obstructed);
    auto separated = design;
    separated["holds"][0]["x"] = 4;
    separated["holds"][0]["w"] = 2;
    blocked(separated);
  });
  suite.run("cargo port sees declared interior on both inclusive hold endpoint decks", [&] {
    const int grid_width = active.data().at("grid").at("w").get<int>();
    for (const int deck : {0, 2}) {
      auto design = volume(3, 7, 6, hold(0, 2, 4, 5, 3, 5));
      const auto id = design.at("nextId").get<int>();
      design["nextId"] = id + 1;
      const auto index = design["decks"][deck]["modules"].size();
      design["decks"][deck]["modules"].push_back({{"id", id}, {"type", "dockingPort"},
          {"x", 2}, {"y", 7}, {"r", 1}, {"interface", "cargo"}});
      accepted(design, active, schema);
      design["decks"][deck]["modules"][index]["r"] = 3;
      for (int x = 4; x < grid_width; ++x) for (int y = 7; y < 9; ++y)
        design["decks"][deck]["floors"].erase(std::to_string(x) + "," + std::to_string(y));
      for (int x = 4; x < grid_width; ++x) for (int y = 7; y < 9; ++y)
        require(!design["decks"][deck]["floors"].contains(std::to_string(x) + "," + std::to_string(y)),
                "The complete real outward floor ray is absent through the active grid edge");
      const std::string path = "/blueprint/decks/" + std::to_string(deck) +
                               "/modules/" + std::to_string(index);
      accepted(design, active, schema);
      DockOptions options;
      options.portReachability = false; options.matchingAirlock = false;
      const auto docked = dock(design.dump(), deck, id, visitor().dump(), active, schema, options);
      const auto &target = docked.at("data").at("target");
      const auto &outward = docked.at("data").at("checks").at("d");
      require(target.at("deck") == deck && target.at("moduleId") == id &&
                  outward.at("status") == "FAIL" &&
                  outward.at("details").at("exteriorOutward") == false &&
                  outward.at("details").at("approachClear") == false,
              "Both first and last spanned deck retain interior classification and obstructed approach with no real outward floors");
      finding(docked, "dock_blocked_approach", "/host" + path);
    }
  });
  suite.run("a visitor cargo airlock facing a hold does not qualify for F21", [&] {
    const auto configured = orthogonal_rules(active, schema);
    auto host = station();
    auto &port = host["decks"][0]["modules"].back();
    port["interface"] = "cargo";
    port["x"] = 2;
    port["y"] = 6;
    port["r"] = 1;
    auto ship = volume(3, 7, 6, hold(1, 2, 3, 5, 3, 5));
    ship["buildType"] = "ship";
    add_module(ship, "microEngine", 9, 10);
    auto &airlock = ship["decks"][0]["modules"][3];
    airlock["interface"] = "cargo";
    airlock["r"] = 3;
    auto &floors = ship["decks"][0]["floors"];
    const int grid_width = active.data().at("grid").at("w").get<int>();
    for (int x = 3; x < grid_width; ++x)
      floors.erase(std::to_string(x) + ",5");
    accepted(ship, active, schema);

    const auto exterior = dock_at_port(host, ship, configured, schema);
    const auto &exterior_check = exterior.at("data").at("checks").at("c");
    const auto &exterior_details = exterior_check.at("details");
    require(exterior.at("pass") == true && exterior_check.at("status") == "PASS" &&
                exterior.at("data").at("pending") == false &&
                exterior_details.at("airlockCount") == 1 &&
                exterior_details.at("compatibleInterfaceCount") == 1 &&
                exterior_details.at("exteriorOutwardCount") == 1 &&
                exterior_details.at("sameDeckExteriorCount") == 1 &&
                exterior_details.at("alignedAirlockCount") == 1 &&
                !has_issue(exterior, "pending_F21"),
            "Outside the hold span the cargo airlock satisfies resolved F03/F21 alignment");

    ship["holds"][0]["firstDeck"] = 0;
    DockOptions options;
    options.structural = false;
    const auto interior = dock_at_port(host, ship, configured, schema, options);
    const auto &interior_check = interior.at("data").at("checks").at("c");
    require(interior.at("pass") == false && interior_check.at("status") == "FAIL" &&
                interior.at("data").at("pending") == false &&
                interior_check.at("details").at("airlockCount") == 1 &&
                interior_check.at("details").at("compatibleInterfaceCount") == 1 &&
                interior_check.at("details").at("exteriorOutwardCount") == 0 &&
                interior_check.at("details").at("sameDeckExteriorCount") == 0 &&
                interior_check.at("details").at("alignedAirlockCount") == 0 &&
                !has_issue(interior, "pending_F21"),
            "Extending the span to the airlock deck keeps the interface match but removes the exterior candidate");
    const auto &unmatched = finding(interior, "dock_no_matching_airlock", "/visitor/blueprint/decks");
    require(unmatched.at("details").at("check") == "c" &&
                unmatched.at("details").at("interface") == "cargo" &&
                unmatched.at("details").at("maximumDistanceCells") == 1,
            "The failed check identifies the required cargo interface");
  });
  suite.run("carried hold volume uses each exact envelope edge independently of material", [&] {
    const auto child_at = [](int dx, int dy) {
      auto child = blank(); child["name"] = "Real carried hold";
      child["decks"].push_back({{"name", "Upper catwalk"}, {"floors", Json::object()},
                                {"modules", Json::array()}});
      for (int d = 0; d < 2; ++d)
        for (int x = 0; x < 3; ++x) for (int y = 0; y < 5; ++y)
          child["decks"][d]["floors"][std::to_string(x + dx) + "," + std::to_string(y + dy)] = true;
      child["decks"][1]["floors"].erase(std::to_string(2 + dx) + "," + std::to_string(1 + dy));
      for (const auto &m : {Json{{"id", 1}, {"type", "cockpit"}, {"x", dx}, {"y", dy}, {"r", 0}},
                           Json{{"id", 2}, {"type", "microReactor"}, {"x", 1 + dx}, {"y", dy}, {"r", 0}},
                           Json{{"id", 3}, {"type", "microLifeSupport"}, {"x", 2 + dx}, {"y", dy}, {"r", 0}},
                           Json{{"id", 4}, {"type", "airlock"}, {"x", dx}, {"y", 3 + dy}, {"r", 1}},
                           Json{{"id", 5}, {"type", "microEngine"}, {"x", 2 + dx}, {"y", 3 + dy}, {"r", 0}},
                           Json{{"id", 6}, {"type", "ladder"}, {"x", 1 + dx}, {"y", 2 + dy}, {"r", 0}}})
        child["decks"][0]["modules"].push_back(m);
      child["decks"][1]["modules"].push_back({{"id", 7}, {"type", "ladder"},
          {"x", 1 + dx}, {"y", 2 + dy}, {"r", 0}});
      child["nextId"] = 8;
      child["holds"] = Json::array({hold(0, 1, 1 + dx, 1 + dy, 2, 2)});
      return child;
    };
    const auto carrier_for = [&](const Json &child) {
      auto parent = station();
      const auto berth = add_module(parent, "shuttleDock", 12, 5);
      require(berth == 6, "Real carrier fixture keeps independently known module identity");
      fill(parent, 0, 12, 5, 4, 6);
      parent["decks"][0]["modules"].back()["craft"] = child;
      return parent;
    };
    const Json *limits = nullptr;
    for (const auto &part : active.data().at("parts"))
      if (part.at("id") == "shuttleDock") limits = &part.at("carrier");
    require(limits && limits->at("maxWidthM") == 6 && limits->at("maxLengthM") == 10 &&
                limits->at("maxDecks") == 5,
            "The real catalogue6x10 shuttle berth is the tested inclusive envelope");
    struct Extension { int dx, dy, x, y, w, h, width, length; };
    for (const auto edge : {Extension{0, 0, 2, 1, 2, 2, 8, 10},
                            Extension{1, 0, 0, 1, 2, 2, 8, 10},
                            Extension{0, 1, 1, 0, 2, 3, 6, 12},
                            Extension{0, 0, 0, 3, 2, 3, 6, 12}}) {
      auto child = child_at(edge.dx, edge.dy);
      accepted(child, active, schema);
      const auto original_child = import_definition(child.dump(), active, schema);
      auto parent = carrier_for(child);
      accepted(parent, active, schema);
      const auto before = import_definition(parent.dump(), active, schema);
      require(original_child.ok() && before.ok() &&
                  original_child.value->definition.at("derived").at("widthM") == 6 &&
                  original_child.value->definition.at("derived").at("lengthM") == 10,
              "Real3x5 material and partial second-deck opening fit6x10 before volume extension");
      child["holds"][0] = hold(0, 1, edge.x, edge.y, edge.w, edge.h);
      accepted(child, active, schema);
      parent["decks"][0]["modules"].back()["craft"] = child;
      const auto report = validate(parent.dump(), active, schema);
      const auto &item = finding(report, "carried_fit", "/blueprint/decks/0/modules/5/craft");
      require(report.at("pass") == false && item.at("details") ==
                  Json{{"deck", 0}, {"moduleId", 6}, {"widthM", edge.width},
                       {"lengthM", edge.length}, {"deckCount", 2}, {"limits", *limits},
                       {"rule", "/validation/checks/invalid_blueprint"}},
              "Each carried bbox arithmetic edge reports exact measured dimensions, active limits and nested source identity");
      require(!has_issue(report, "carried_not_ready") && !has_issue(report, "hold_access") &&
                  !has_issue(report, "hold_open_column"),
              "The actual child remains structurally sound; only its carried envelope is too large");
      const auto after = import_definition(parent.dump(), active, schema);
      const auto enlarged_child = import_definition(child.dump(), active, schema);
      require(after.ok() && enlarged_child.ok(), "Oversize carried drafts remain inspectable imports");
      auto old_child_totals = original_child.value->definition.at("derived");
      auto child_totals = enlarged_child.value->definition.at("derived");
      old_child_totals.erase("widthM"); old_child_totals.erase("lengthM");
      child_totals.erase("widthM"); child_totals.erase("lengthM");
      require(child_totals == old_child_totals,
              "All child material totals are unchanged by each empty hold extension");
      auto old_parent_totals = before.value->definition.at("derived");
      auto parent_totals = after.value->definition.at("derived");
      require(parent_totals.at("carriedCraft")[0].at("widthM") == edge.width &&
                  parent_totals.at("carriedCraft")[0].at("lengthM") == edge.length,
              "Independent normalized carried manifest agrees with structural envelope dimensions");
      for (auto *totals : {&old_parent_totals, &parent_totals})
        for (auto &craft : (*totals)["carriedCraft"]) {
          craft.erase("widthM"); craft.erase("lengthM");
        }
      require(parent_totals == old_parent_totals,
              "Parent material/cost/capacity totals remain identical; only child envelope metadata grows");
      DockOptions options; options.matchingAirlock = false;
      const auto docked = dock(parent.dump(), 0, 5, visitor().dump(), active, schema, options);
      const auto &nested = finding(docked, "carried_fit", "/host/blueprint/decks/0/modules/5/craft");
      require(nested.at("details") == item.at("details") &&
                  docked.at("data").at("checks").at("a").at("status") == "FAIL",
              "Real docking retains the exact carried-fit nested host path and enabled structural failure");
    }
  });
  suite.run("nested and wrapped hold errors preserve their public source paths", [&] {
    auto child = volume(); child["holds"][0]["lastDeck"] = 3;
    auto carrier = base("station");
    add_module(carrier, "shuttleDock", 12, 5);
    carrier["decks"][0]["modules"].back()["craft"] = child;
    const auto path = "/decks/0/modules/4/craft/holds/0";
    finding(validate(carrier.dump(), active, schema), "hold_span", path);
    const auto wrapped = Json{{"schema", "apsis-ship-definition-v4"}, {"blueprint", carrier},
      {"rulesVersion", 4}, {"rulesSha256", active.sha256()}, {"rules", active.data()},
      {"derived", Json::object()}, {"validation", nullptr}};
    const auto wrapped_report = validate(wrapped.dump(), active, schema);
    finding(wrapped_report, "hold_span", std::string("/blueprint") + path);
    const auto docked = dock(station().dump(), 0, 5, carrier.dump(), active, schema);
    finding(docked, "hold_span", std::string("/visitor") + path);
    finding(dock(carrier.dump(), 0, 5, visitor().dump(), active, schema), "hold_span", std::string("/host") + path);
  });
  suite.run("a rounded hold fraction in a craft on carrier deck 1 is reported", [&] {
    auto child = volume();
    child["buildType"] = "ship";
    child["holds"][0]["lastDeck"] = "__raw_number__";
    auto carrier = station();
    carrier["decks"].push_back({{"name", "Deck 2"}, {"floors", carrier["decks"][0]["floors"]}, {"modules", Json::array()}});
    const auto id = carrier.at("nextId").get<int>();
    carrier["nextId"] = id + 1;
    carrier["decks"][1]["modules"].push_back({{"id", id}, {"type", "shuttleDock"}, {"x", 12}, {"y", 5}, {"r", 0}, {"craft", child}});
    const auto report = import_definition(with_raw_number(carrier, "1.99999999999999999999"), active, schema);
    require(!report.ok() && issue(report.issues, "schema_error", "/decks/1/modules/0/craft/holds/0/lastDeck"),
            "Carried craft on every carrier deck are checked for rounded hold fractions");
  });

  suite.run("a floorless part covering all but the last hold row leaves the column open", [&] {
    auto d = volume(3, 7, 6, hold(0, 2, 8, 5, 1, 2));
    for (int deck : {1, 2}) {
      d["decks"][deck]["floors"].erase("8,5");
      d["decks"][deck]["floors"].erase("8,6");
    }
    const auto id = d.at("nextId").get<int>();
    d["nextId"] = id + 1;
    d["decks"][1]["modules"].push_back({{"id", id}, {"type", "cockpit"}, {"x", 8}, {"y", 5}, {"r", 0}});
    const auto report = validate(d.dump(), active, schema);
    require(has_issue(report, "missing_floor") && !has_issue(report, "hold_open_column"),
            "(8,6) stays open on every upper deck");
    d["decks"][2]["floors"]["8,6"] = true;
    require(has_issue(validate(d.dump(), active, schema), "hold_open_column"), "Flooring the last cell closes it");
  });

  return suite.finish();
}
