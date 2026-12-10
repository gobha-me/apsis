#include "test_support.hpp"

#include <array>
#include <cstdint>
#include <string>

int main() {
  using namespace test;
  Suite suite;
  const auto schema_set = schemas();
  const auto active = rules(schema_set);

  for (const auto *stem : {"wren", "skiff", "kestrel-tender"}) {
    suite.run(std::string(stem) + " has an engine and no pending_F20", [&] {
      const auto source = Json::parse(read(std::string("fixtures/v3/apsis-") +
                                          stem + "-definition-v3.json"));
      bool has_engine = false;
      for (const auto &deck : source.at("blueprint").at("decks")) {
        for (const auto &module : deck.at("modules")) {
          for (const auto &part : active.data().at("parts")) {
            if (part.at("id") == module.at("type") &&
                part.value("system", std::string()) == "engine")
              has_engine = true;
          }
        }
      }
      require(has_engine, "canonical regression fixture must have an engine");
      const auto imported =
          import_definition(source.dump(), active, schema_set);
      require(imported.ok(), "engine-equipped canonical ship must import");
      require(std::none_of(imported.issues.begin(), imported.issues.end(),
                           [](const Issue &item) {
                             return item.code == "pending_F20";
                           }),
              "engine-equipped canonical ship must not exclude F20 evaluations");
      for (const auto &item :
           imported.value->definition.at("validation").at("issues")) {
        require(item.at("code") != "pending_F20",
                "exported issue list must also omit pending_F20");
      }
    });
  }

  suite.run("current and migrated imports carry only the F21 docking warning", [&] {
    for (const auto &source : {blank("station").dump(),
                              read("fixtures/v3/apsis-wren-definition-v3.json")}) {
      const auto imported = import_definition(source, active, schema_set);
      require(imported.ok(), "Both source versions must yield a definition");
      const auto &exported = imported.value->definition.at("validation").at("issues");
      auto typed_docking = Json::array();
      auto exported_docking = Json::array();
      for (const auto &item : imported.issues)
        if (item.code == "pending_docking")
          typed_docking.push_back(Json{{"path", item.path}, {"severity", item.severity},
                                       {"findings", item.details.at("findings")}});
      for (const auto &item : exported)
        if (item.at("code") == "pending_docking")
          exported_docking.push_back(Json{{"path", item.at("path")}, {"severity", item.at("severity")},
                                          {"findings", item.at("details").at("findings")}});
      const auto expected = Json::array({{{"path", "/derived"}, {"severity", "warning"},
                                          {"findings", Json::array({"F21"})}}});
      require(typed_docking == expected && exported_docking == expected,
              "Both issue streams must retain exactly one F21 docking advisory at /derived");
    }
  });

  suite.run("module grid capacity is exact even when footprints overlap", [&] {
    auto source = blank();
    const auto capacity = active.data().at("grid").at("w").get<std::uint64_t>() *
                          active.data().at("grid").at("h").get<std::uint64_t>();
    auto &modules = source["decks"][0]["modules"];
    // Unique IDs and valid one-cell catalogue parts isolate the count guard.
    // Structural overlap legality belongs to the validator, not this importer.
    for (std::uint64_t id = 1; id <= capacity; ++id)
      modules.push_back({{"id", id},
                         {"type", "microReactor"},
                         {"x", 0},
                         {"y", 0},
                         {"r", 0}});
    source["nextId"] = capacity + 1;
    require(import_definition(source.dump(), active, schema_set).ok(),
            "exactly grid capacity modules must pass importer count checks");

    modules.push_back({{"id", capacity + 1},
                       {"type", "microReactor"},
                       {"x", 0},
                       {"y", 0},
                       {"r", 0}});
    source["nextId"] = capacity + 2;
    const auto over = import_definition(source.dump(), active, schema_set);
    require(!over.ok(), "one module beyond grid capacity must fail import");
    require(issue(over.issues, "grid_capacity", "/decks/0"),
            "module count overflow must identify the deck with grid_capacity");
  });

  suite.run("matching rules hash cannot hide changed embedded rules", [&] {
    const auto initial = import_definition(blank().dump(), active, schema_set);
    require(initial.ok(), "reference v4 definition must import");
    const auto unchanged = import_definition(initial.value->definition.dump(),
                                             active, schema_set);
    require(unchanged.ok() && !unchanged.value->migration.rulesIdentityChanged,
            "unchanged v4 rules identity must remain unchanged");

    auto altered = initial.value->definition;
    altered["rules"]["floorCost"] =
        active.data().at("floorCost").get<double>() + 1;
    require(altered.at("rulesSha256") == active.sha256() &&
                altered.at("rulesVersion") == active.version(),
            "hash and version must match while embedded rules differ");
    const auto imported =
        import_definition(altered.dump(), active, schema_set);
    require(imported.ok(), "embedded rules are informational and replaceable");
    require(imported.value->migration.rulesIdentityChanged,
            "changed embedded rules must report identity change despite matching hash");
    require(imported.value->definition.at("rules") == active.data(),
            "active rules must replace the changed embedded snapshot");
    require(imported.value->definition.at("rulesSha256") == active.sha256(),
            "export must retain the active exact-byte rules hash");
    require(imported.value->definition.at("derived") ==
                initial.value->definition.at("derived"),
            "changed embedded rules must not affect recomputed direct totals");
  });
  suite.run("#99 baseline: capacity comes from modules, not floor area", [&] {
    auto source = blank();
    source["loads"] = {{"cargo", 0}, {"jumpFuel", 0}, {"sublightFuel", 0}};
    auto second_deck = source["decks"][0];
    source["decks"].push_back(std::move(second_deck));
    source["decks"][1]["name"] = "Second deck";
    for (auto &deck : source["decks"])
      for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 3; ++y)
          deck["floors"][std::to_string(x) + "," + std::to_string(y)] = true;

    // Design §5.2 documents existing import arithmetic; this is deliberately
    // a planning blueprint, not a flight-ready design. Declared-hold grouping
    // and its overlap rules are still implementation work in #99.
    const auto check = [&](int ordinary, int hidden, double structure,
                           double components) {
      for (double fraction : {0.0, 0.25, 0.5, 1.0}) {
        source["loads"]["cargo"] = fraction;
        const auto imported =
            import_definition(source.dump(), active, schema_set);
        require(imported.ok(), "Valid load fraction must import");
        const auto &derived = imported.value->definition.at("derived");
        require(derived.at("cargo") == ordinary && derived.at("hidden") == hidden,
                "Distinct ordinary and hidden capacities must not vary with fill");
        const auto near = [&](const char *field, double expected) {
          require(numerically_equal(derived.at(field).get<double>(), expected,
                                    active),
                  std::string(field) + " at load " + std::to_string(fraction) +
                      ": expected " + std::to_string(expected) + ", got " +
                      derived.at(field).dump());
        };
        near("structureMass", structure);
        near("componentMass", components);
        near("dryMass", structure + components);
        // v4 uses 1 tonne per cargo unit; both kinds contribute load mass.
        near("currentMass", structure + components +
                                fraction * (ordinary + hidden));
      }
    };

    // Twenty-four 0.15 t floor cells carry no cargo, even at full load.
    check(0, 0, 3.6, 0);
    source["decks"][1]["modules"].push_back(
        {{"id", 1}, {"type", "hidden"}, {"x", 0}, {"y", 0}, {"r", 0}});
    source["nextId"] = 2;
    check(0, 10, 3.6, 4);

    source["decks"][0]["modules"].push_back(
        {{"id", 2}, {"type", "cargo"}, {"x", 0}, {"y", 0}, {"r", 0}});
    source["nextId"] = 3;
    check(10, 10, 3.6, 7);

    // Same part type but a distinct module must contribute independently.
    source["decks"][0]["modules"].push_back(
        {{"id", 3}, {"type", "cargo"}, {"x", 2}, {"y", 0}, {"r", 0}});
    source["nextId"] = 4;
    check(20, 10, 3.6, 10);

    source["decks"][0]["floors"]["4,0"] = true;
    check(20, 10, 3.75, 10);

    for (double fraction : {-0.01, 1.01}) {
      source["loads"]["cargo"] = fraction;
      const auto rejected = import_definition(source.dump(), active, schema_set);
      require(!rejected.ok() && issue(rejected.issues, "schema_error", "/loads/cargo"),
              "Out-of-range cargo fractions cannot produce mass totals");
    }
    source["loads"]["cargo"] = 1;

    // A repeated physical ID is malformed input, not a second cargo module.
    // This differs from allowed repeated hold declarations in the future format.
    source["decks"][1]["modules"][0]["id"] = 2;
    const auto duplicate = import_definition(source.dump(), active, schema_set);
    require(!duplicate.ok() &&
                issue(duplicate.issues, "invalid_id", "/decks/1/modules/0/id"),
            "A duplicate physical module ID across decks must be rejected");
  });
  return suite.finish();
}
