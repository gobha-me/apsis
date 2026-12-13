#include "test_support.hpp"

#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/validator.hpp>

#include <algorithm>
#include <chrono>
#include <vector>
#include <tuple>

namespace {
using namespace test;

std::string repeat(std::string_view unit, std::size_t count) {
  std::string result;
  for (std::size_t i = 0; i < count; ++i)
    result += unit;
  return result;
}

void accepted(const Json &blueprint, const RulesSnapshot &active,
              const SchemaSet &schema) {
  const auto imported = import_definition(blueprint.dump(), active, schema);
  require(imported.ok(), "grapheme-boundary input must import: " +
                             Json(imported.issues).dump());
  require(imported.value->definition.at("blueprint") == blueprint,
          "name validation must retain all input bytes and unrelated fields");
  const auto again = import_definition(imported.value->definition.dump(), active,
                                       schema);
  require(again.ok() && again.value->definition == imported.value->definition,
          "export and reimport must preserve grapheme name bytes");
}

void rejected_name(const Json &input, const RulesSnapshot &active,
                   const SchemaSet &schema, std::string_view path = "/name") {
  const auto imported = import_definition(input.dump(), active, schema);
  require(!imported.ok() && issue(imported.issues, "field_limit", path),
          "one cluster beyond active name limit must reject at " +
              std::string(path) + ": " + Json(imported.issues).dump());
}

RulesSnapshot cap(const RulesSnapshot &active, const SchemaSet &schema,
                  std::size_t maximum) {
  auto data = active.data();
  data["technicalLimits"]["maxBlueprintNameCharacters"] = maximum;
  data["defaults"]["shipName"] = "S";
  data["defaults"]["stationName"] = "T";
  auto loaded = load_rules(data.dump(), schema);
  require(loaded.ok(), "coherent active grapheme cap must load");
  return std::move(*loaded.value);
}

struct TemporarySchemas {
  std::filesystem::path directory;
  TemporarySchemas() {
    directory = std::filesystem::temp_directory_path() /
                ("shipyard-grapheme-schemas-" +
                 std::to_string(std::chrono::steady_clock::now()
                                    .time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    for (const auto &entry : std::filesystem::directory_iterator(
             std::filesystem::path(SHIPYARD_SOURCE_DIR) / "schemas"))
      std::filesystem::copy_file(entry.path(), directory / entry.path().filename());
    std::ofstream stream(directory / "scalar.schema.json");
    stream << R"({"$schema":"https://json-schema.org/draft/2020-12/schema","$id":"https://test.invalid/scalar","type":"string","minLength":2,"maxLength":2})";
    require(stream.good(), "real temporary scalar schema must be written");
  }
  ~TemporarySchemas() { std::filesystem::remove_all(directory); }
};
} // namespace

int main() {
  using namespace test;
  const auto schema = schemas();
  const auto active = rules(schema);
  Suite suite;

  // Luna, under owner delegation 2026-11-23: independent literal examples of
  // extended grapheme clusters; expected counts never call a production helper.
  const std::vector<std::pair<std::string, std::string>> clusters{
      {"ASCII", "a"}, {"astral emoji", "\U0001F680"},
      {"combining acute", "e\u0301"},
      {"emoji modifier", "\U0001F44D\U0001F3FD"},
      {"ZWJ family", "\U0001F468\u200D\U0001F469\u200D\U0001F467\u200D\U0001F466"},
      {"regional indicator pair", "\U0001F1FA\U0001F1F8"},
      {"England subdivision flag", "\U0001F3F4\U000E0067\U000E0062\U000E0065"
                                   "\U000E006E\U000E0067\U000E007F"},
      {"Indic conjunct", "\u0915\u094D\u0937"},
      {"Hangul syllable", "\u1100\u1161\u11A8"},
      {"composed acute", "\u00E9"}};
  for (const auto &[label, cluster] : clusters) {
    suite.run(label + " 80 clusters import byte-exact and 81 reject", [&] {
      auto blueprint = blank();
      blueprint["name"] = repeat(cluster, 80);
      accepted(blueprint, active, schema);
      blueprint["name"] = repeat(cluster, 81);
      rejected_name(blueprint, active, schema);
    });
  }

  suite.run("regional indicator state groups both even and odd runs", [&] {
    auto blueprint = blank();
    for (const auto scalar_count : {159, 160}) {
      blueprint["name"] = repeat("\U0001F1FA", scalar_count);
      accepted(blueprint, active, schema); // ceil(count/2) is exactly 80.
    }
    blueprint["name"] = repeat("\U0001F1FA", 161);
    rejected_name(blueprint, active, schema); // Exactly 81 independent clusters.
  });

  suite.run("non-regional text resets flag pairing", [&] {
    const auto narrow = cap(active, schema, 3);
    auto blueprint = blank();
    // Singleton indicator, ASCII, then a flag and an optional singleton.
    blueprint["name"] = "\U0001F1FAx\U0001F1E8\U0001F1E6";
    accepted(blueprint, narrow, schema);
    blueprint["name"] = "\U0001F1FAx\U0001F1E8\U0001F1E6\U0001F1F8";
    rejected_name(blueprint, narrow, schema);
  });

  suite.run("emoji ZWJ joining requires pictographs on both sides", [&] {
    const auto narrow = cap(active, schema, 1);
    auto blueprint = blank();
    blueprint["name"] = "\U0001F469\U0001F3FD\u200D\U0001F680";
    accepted(blueprint, narrow, schema);
    blueprint["name"] = "x\u200D";
    accepted(blueprint, narrow, schema);
    blueprint["name"] = "x\u200D\U0001F680";
    rejected_name(blueprint, narrow, schema);
    blueprint["name"] = "\U0001F469\U0001F3FD\u200Dx";
    rejected_name(blueprint, narrow, schema);
  });

  suite.run("combining mark position determines flag and emoji boundaries", [&] {
    const auto one = cap(active, schema, 1);
    const auto two = cap(active, schema, 2);
    auto blueprint = blank();

    // An accent after the RI pair stays with the flag. Between the two
    // indicators, it attaches to the first and interrupts the pair.
    blueprint["name"] = "\U0001F1FA\U0001F1F8\u0301";
    accepted(blueprint, one, schema);
    blueprint["name"] = "\U0001F1FA\u0301\U0001F1F8";
    accepted(blueprint, two, schema);
    rejected_name(blueprint, one, schema);

    // An Extend before the ZWJ still permits emoji joining. After the ZWJ
    // it stays in the first cluster and the rocket starts a second cluster.
    blueprint["name"] = "\U0001F469\u0301\u200D\U0001F680";
    accepted(blueprint, one, schema);
    blueprint["name"] = "\U0001F469\u200D\u0301\U0001F680";
    accepted(blueprint, two, schema);
    rejected_name(blueprint, one, schema);
  });

  suite.run("Unicode 18 joins a leading Indic linker to its consonant", [&] {
    const auto narrow = cap(active, schema, 1);
    auto blueprint = blank();
    // Unicode 18.0 GraphemeBreakTest.txt groups 094D, 0308 and 0915.
    const std::string name = "\u094D\u0308\u0915";
    blueprint["name"] = name;
    accepted(blueprint, narrow, schema);
    blueprint["name"] = name + "x";
    rejected_name(blueprint, narrow, schema);
  });

  suite.run("one-grapheme and leading combining names keep exact boundaries", [&] {
    const auto narrow = cap(active, schema, 1);
    auto blueprint = blank();
    blueprint["name"] = "e\u0301";
    accepted(blueprint, narrow, schema);
    blueprint["name"] = "e\u0301x";
    rejected_name(blueprint, narrow, schema);
    blueprint["name"] = repeat("\u0301", 80);
    accepted(blueprint, narrow, schema); // Leading Extend run is one cluster.
    blueprint["name"] = repeat("\u0301", 80) + "x";
    rejected_name(blueprint, narrow, schema);
  });

  suite.run("canonically equivalent names retain distinct original bytes", [&] {
    auto composed = blank();
    auto decomposed = blank();
    composed["name"] = repeat("\u00E9", 80);
    decomposed["name"] = repeat("e\u0301", 80);
    accepted(composed, active, schema);
    accepted(decomposed, active, schema);
    require(composed.at("name") != decomposed.at("name"),
            "the independent fixtures must have different Unicode encodings");
  });

  suite.run("nested craft name uses the same cap and precise child path", [&] {
    auto carrier = blank();
    auto child = blank();
    child["name"] = repeat("\U0001F44D\U0001F3FD", 80);
    carrier["decks"][0]["modules"].push_back(
        {{"id", 1}, {"type", "shuttleDock"}, {"x", 1}, {"y", 1}, {"r", 0},
         {"craft", child}});
    carrier["nextId"] = 2;
    accepted(carrier, active, schema);
    carrier["decks"][0]["modules"][0]["craft"]["name"] =
        repeat("\U0001F44D\U0001F3FD", 81);
    rejected_name(carrier, active, schema, "/decks/0/modules/0/craft/name");
  });

  suite.run("v3 imports preserve mixed names at the active cap", [&] {
    const auto narrow = cap(active, schema, 5);
    auto wrapper =
        Json::parse(read("fixtures/v3/apsis-wren-definition-v3.json"));
    // Five clusters: ASCII, rocket, decomposed acute, emoji modifier/ZWJ,
    // and flag. The historical wrapper includes its own rules snapshot.
    const std::string name = "A\U0001F680e\u0301"
                             "\U0001F469\U0001F3FD\u200D\U0001F680"
                             "\U0001F1FA\U0001F1F8";
    auto &blueprint = wrapper.at("blueprint");
    blueprint["name"] = name;
    for (const auto *source : {&blueprint, &wrapper}) {
      const auto imported = import_definition(source->dump(), narrow, schema);
      require(imported.ok(), "v3 input at the active grapheme cap must import: " +
                                 Json(imported.issues).dump());
      require(imported.value->migration.sourceVersion == 3 &&
                  imported.value->migration.targetVersion == 4,
              "accepted v3 name must go through v4 migration");
      require(imported.value->definition.at("blueprint").at("name") == name,
              "migration must retain the exact mixed name bytes");
    }
    blueprint["name"] = name + "x";
    rejected_name(blueprint, narrow, schema);
    rejected_name(wrapper, narrow, schema, "/blueprint/name");
  });

  suite.run("v3 carried craft names obey the active cap during migration", [&] {
    const auto narrow = cap(active, schema, 2);
    auto wrapper = Json::parse(
        read("fixtures/v3/apsis-kestrel-tender-definition-v3.json"));
    const Json::json_pointer craft_path("/blueprint/decks/1/modules/10/craft");
    const std::string name = "e\u0301\U0001F469\U0001F3FD\u200D\U0001F680";
    wrapper["blueprint"]["name"] = "KT";
    wrapper.at(craft_path)["name"] = name;

    const auto imported = import_definition(wrapper.dump(), narrow, schema);
    require(imported.ok(), "v3 craft at the active cap must migrate: " +
                               Json(imported.issues).dump());
    const auto &definition = imported.value->definition;
    const auto &craft = definition.at(craft_path);
    require(craft.at("schema") == "apsis-shipyard-v4" && craft.at("name") == name,
            "migration must preserve the exact carried name in the v4 craft");
    require(definition.at("derived").at("carriedCraft").at(0).at("name") == name,
            "the carried craft summary must use the migrated name bytes");

    wrapper.at(craft_path)["name"] = name + "x";
    rejected_name(wrapper, narrow, schema, craft_path.to_string() + "/name");
  });

  suite.run("active grapheme cap overrides the v4 definition's rules", [&] {
    const auto narrower = cap(active, schema, 79);
    const auto wider = cap(active, schema, 81);
    // Five clusters. A letter with an Arabic prepend character, a consonant
    // with an Indic spacing mark, a decomposed accent, a ZWJ emoji, and a flag.
    const auto name = repeat("\u0600A\u0915\u0903e\u0301"
                             "\U0001F469\U0001F3FD\u200D\U0001F680"
                             "\U0001F1FA\U0001F1F8",
                             16);
    const auto original = import_definition(blank().dump(), narrower, schema);
    require(original.ok(), "v4 definition under the narrower cap must import");
    auto wrapper = original.value->definition;
    wrapper["blueprint"]["name"] = name;
    rejected_name(wrapper, narrower, schema, "/blueprint/name");

    for (const bool escape_unicode : {false, true}) {
      const auto imported = import_definition(
          wrapper.dump(-1, ' ', escape_unicode), active, schema);
      require(imported.ok(), "an 80-cluster v4 name must fit the active cap");
      const auto &definition = imported.value->definition;
      require(definition.at("blueprint").at("name") == name,
              "literal and escaped JSON must preserve the same UTF-8 name");
      require(imported.value->migration.rulesIdentityChanged &&
                  definition.at("rulesSha256") == active.sha256(),
              "import must report and apply the active rules identity");
    }

    auto blueprint = blank();
    blueprint["name"] = name + "x";
    const auto wide_export = import_definition(blueprint.dump(), wider, schema);
    require(wide_export.ok(), "an 81-cluster name must fit the wider rules");
    rejected_name(wide_export.value->definition, active, schema,
                  "/blueprint/name");
  });

  suite.run("validation and performance preserve keycap emoji at the cap", [&] {
    const auto imported = import_definition(
        read("fixtures/v3/apsis-wren-definition-v3.json"), active, schema);
    require(imported.ok(), "Wren must import as a v4 definition");
    auto wrapper = imported.value->definition;
    // Digit, emoji variation selector, and combining keycap form one cluster.
    const std::string keycap = "1\uFE0F\u20E3";
    const auto name = repeat(keycap, 80);
    wrapper["blueprint"]["name"] = name;
    const auto at_limit = wrapper.dump();
    for (const auto &report : {validate(at_limit, active, schema),
                               perf(at_limit, active, schema)}) {
      const auto &data = report.at("data");
      require(data.is_object() &&
                  data.at("definition").at("blueprint").at("name") == name,
              "result must preserve the 80-cluster name: " +
                  report.at("operation").dump());
    }

    wrapper["blueprint"]["name"] = name + keycap;
    const auto over_limit = wrapper.dump();
    for (const auto &report : {validate(over_limit, active, schema),
                               perf(over_limit, active, schema)}) {
      const auto &issues = report.at("issues");
      require(report.at("status") == "FAIL" && report.at("data").is_null() &&
                  std::any_of(issues.begin(), issues.end(), [](const Json &item) {
                    return item.at("code") == "field_limit" &&
                           item.at("severity") == "error" &&
                           item.at("path") == "/blueprint/name";
                  }),
              "result must reject the 81-cluster name: " +
                  report.at("operation").dump());
    }
  });

  suite.run("active caps 3 and 100 govern names and both design defaults", [&] {
    for (const std::size_t maximum : {3, 100}) {
      const auto configured = cap(active, schema, maximum);
      auto blueprint = blank();
      blueprint["name"] = repeat("e\u0301", maximum);
      accepted(blueprint, configured, schema);
      blueprint["name"] = repeat("e\u0301", maximum + 1);
      rejected_name(blueprint, configured, schema);
      for (const auto *key : {"shipName", "stationName"}) {
        auto data = configured.data();
        const auto name = repeat("\U0001F468\u200D\U0001F469\u200D\U0001F467", maximum);
        data["defaults"][key] = name;
        const auto loaded = load_rules(data.dump(), schema);
        require(loaded.ok() && loaded.value->data().at("defaults").at(key) == name,
                "rule design defaults must accept grapheme endpoint byte-exact");
        data["defaults"][key] = name + "x";
        const auto over = load_rules(data.dump(), schema);
        require(!over.ok() && issue(over.issues, "invalid_rules",
                                   "/defaults/" + std::string(key)),
                "over-cap rule design default must reject at its own field");
      }
    }
  });

  suite.run("migration notes retain their scalar limit", [&] {
    auto blueprint = blank();
    blueprint["migrationNotes"] = Json::array({repeat("e\u0301", 150)});
    accepted(blueprint, active, schema); // 300 scalars.
    blueprint["migrationNotes"][0] = repeat("e\u0301", 150) + "x";
    const auto over = import_definition(blueprint.dump(), active, schema);
    require(!over.ok() && issue(over.issues, "field_limit", "/migrationNotes/0"),
            "ordinary notes must retain their scalar limit");
  });

  suite.run("generic JSON Schema lengths retain independent scalar semantics", [&] {
    TemporarySchemas files;
    const auto loaded = SchemaSet::load(files.directory);
    require(loaded.ok(), "real scalar test schema must load with bundled schemas");
    require(loaded.value->validate("e\u0301", "scalar").empty(),
            "two scalars forming one grapheme satisfy schema length two");
    require(issue(loaded.value->validate("\U0001F680", "scalar"), "schema_error", ""),
            "one astral scalar is below schema minLength two");
    require(issue(loaded.value->validate("e\u0301x", "scalar"), "schema_error", ""),
            "three scalars exceed schema maxLength two");
  });

  suite.run("grapheme counting keeps control and invalid UTF8 rejections", [&] {
    for (const auto c : {'\0', '\t', '\n', '\x7F'}) {
      auto blueprint = blank();
      blueprint["name"] = std::string("e\u0301") + c;
      const auto bad = import_definition(blueprint.dump(), active, schema);
      require(!bad.ok() && issue(bad.issues, "invalid_text", "/name"),
              "control policy must not change with grapheme counting");
      auto data = cap(active, schema, 3).data();
      data["defaults"]["shipName"] = std::string("e\u0301") + c;
      const auto invalid_default = load_rules(data.dump(), schema);
      require(!invalid_default.ok() && issue(invalid_default.issues, "invalid_rules",
                                            "/defaults/shipName"),
              "rule design default controls must still reject");
    }
    auto blueprint = blank();
    const auto bytes = blueprint.dump();
    const auto pos = bytes.find("Blank");
    auto malformed = bytes;
    malformed.replace(pos, 5, "\xF0\x28\x8C\x28");
    const auto bad = import_definition(malformed, active, schema);
    require(!bad.ok() && issue(bad.issues, "invalid_json", ""),
            "malformed UTF8 must reject in the parser before grapheme decoding");
  });
  suite.run("F22 trims design name margins and supplies the exact fallback", [&] {
    for (const auto &[input, expected] :
         std::vector<std::pair<std::string, std::string>>{
             {"", "Unnamed design"}, {"   ", "Unnamed design"},
             {"  A  B  ", "A  B"}, {"A ", "A"}, {" A", "A"},
             {" \u00A0\u1680\u2000\u2001\u2002\u2003\u2004\u2005\u2006\u2007\u2008\u2009\u200A\u2028\u2029\u202F\u205F\u3000\uFEFF ", "Unnamed design"},
             {"\uFEFF\u00A0e\u0301 \U0001F680\u3000", "e\u0301 \U0001F680"},
             {" \u0085\u200B ", "\u0085\u200B"}}) {
      auto blueprint = blank();
      blueprint["name"] = input;
      blueprint["decks"][0]["name"] = " Main deck ";
      blueprint["migrationNotes"].push_back("  Kept note  ");
      const auto imported = import_definition(blueprint.dump(), active, schema);
      require(imported.ok(), "design name must import: " + Json(imported.issues).dump());
      require(imported.value->migration.changes ==
                  std::vector<std::string>{"/name: normalized design name"},
              "bare design must report the exact root name change");
      auto wrapper = imported.value->definition;
      wrapper["blueprint"]["name"] = input;
      const auto wrapped = import_definition(wrapper.dump(), active, schema);
      require(wrapped.ok() && wrapped.value->migration.changes ==
                  std::vector<std::string>{"/blueprint/name: normalized design name"},
              "wrapped design must report the exact root name change");
      blueprint["name"] = expected;
      require(imported.value->definition.at("blueprint") == blueprint,
              "trim/fallback must change only the design name");
      const auto again = import_definition(canonical_json(imported.value->definition), active, schema);
      require(again.ok() && again.value->definition == imported.value->definition &&
                  again.value->migration.changes.empty(),
              "canonical normalized name must reimport unchanged");
    }
  });

  suite.run("F22 checks the grapheme cap on the trimmed or fallback name", [&] {
    const auto exact = cap(active, schema, 14);
    const auto short_cap = cap(active, schema, 13);
    for (const auto &input : {"", "  "}) {
      auto blueprint = blank();
      blueprint["name"] = input;
      const auto imported = import_definition(blueprint.dump(), exact, schema);
      require(imported.ok() && imported.value->definition.at("blueprint").at("name") == "Unnamed design",
              "fallback must fit an exact fourteen-grapheme cap");
      rejected_name(blueprint, short_cap, schema);
    }
    const auto narrow = cap(active, schema, 3);
    auto blueprint = blank();
    const std::string exact_name = repeat("e\u0301", 3);
    blueprint["name"] = "   " + exact_name + "\u00A0";
    const auto imported = import_definition(blueprint.dump(), narrow, schema);
    require(imported.ok() && imported.value->definition.at("blueprint").at("name") == exact_name,
            "only the normalized name consumes the grapheme budget");
    blueprint["name"] = " " + exact_name + "x ";
    rejected_name(blueprint, narrow, schema);
    for (const auto &input : {"\tA", "A\n", " \r ", "\x7f "}) {
      blueprint["name"] = input;
      const auto rejected = import_definition(blueprint.dump(), active, schema);
      require(!rejected.ok() && issue(rejected.issues, "invalid_text", "/name"),
              "control characters must not be hidden by trimming");
    }
  });

  suite.run("F22 nested craft names normalize independently and reimport stably", [&] {
    auto carrier = blank();
    carrier["name"] = "  Carrier  ";
    auto child = blank();
    child["name"] = "   ";
    carrier["decks"][0]["modules"].push_back(
        {{"id", 1}, {"type", "shuttleDock"}, {"x", 1}, {"y", 1}, {"r", 0},
         {"craft", child}});
    carrier["nextId"] = 2;
    const auto imported = import_definition(carrier.dump(), active, schema);
    require(imported.ok(), "carrier and craft names must import");
    require(imported.value->migration.changes == std::vector<std::string>{
                "/name: normalized design name",
                "/decks/0/modules/0/craft/name: normalized design name"},
            "bare carrier must report both exact name changes");
    auto wrapper = imported.value->definition;
    wrapper["blueprint"] = carrier;
    const auto wrapped = import_definition(wrapper.dump(), active, schema);
    require(wrapped.ok() && wrapped.value->migration.changes == std::vector<std::string>{
                "/blueprint/name: normalized design name",
                "/blueprint/decks/0/modules/0/craft/name: normalized design name"},
            "wrapped carrier must report both exact name changes");
    carrier["name"] = "Carrier";
    carrier["decks"][0]["modules"][0]["craft"]["name"] = "Unnamed design";
    require(imported.value->definition.at("blueprint") == carrier,
            "nested craft must use the exact name fallback");
    const auto again = import_definition(canonical_json(imported.value->definition), active, schema);
    require(again.ok() && again.value->definition == imported.value->definition &&
                again.value->migration.changes.empty(),
            "normalized carried names must not cause repeated changes");
  });

  suite.run("F22 v3 import trims names before exporting v4", [&] {
    auto wrapper = Json::parse(read("fixtures/v3/apsis-kestrel-tender-definition-v3.json"));
    wrapper["blueprint"]["name"] = "";
    // Find the actual craft through the public fixture rather than guessing its module index.
    Json *craft = nullptr;
    for (auto &deck : wrapper["blueprint"]["decks"])
      for (auto &module : deck["modules"])
        if (module.contains("craft") && module["craft"].is_object())
          craft = &module["craft"];
    require(craft != nullptr, "v3 carrier fixture must have a craft");
    (*craft)["name"] = "  Child  ";
    const auto imported = import_definition(wrapper.dump(), active, schema);
    require(imported.ok() && imported.value->migration.sourceVersion == 3 &&
                imported.value->migration.targetVersion == 4,
            "v3 input with blank name must migrate");
    const auto &changes = imported.value->migration.changes;
    require(std::find(changes.begin(), changes.end(),
                      "/blueprint/name: normalized design name") != changes.end(),
            "v3 carrier must report the exact root name change");
    require(std::find(changes.begin(), changes.end(),
                      "/blueprint/decks/1/modules/10/craft/name: normalized design name") != changes.end(),
            "v3 carrier must report the exact carried-craft name change");
    const auto &blueprint = imported.value->definition.at("blueprint");
    require(blueprint.at("name") == "Unnamed design", "migrated carrier must use fallback");
    const auto &notes = blueprint.at("migrationNotes");
    require(std::any_of(notes.begin(), notes.end(), [](const Json &note) {
      return note == "Migrated apsis-shipyard-v3 to apsis-shipyard-v4. Kept the existing geometry, IDs, budget and loads. Normalized design names.";
    }), "v3 note must describe the changed name policy truthfully");
    bool child_found = false;
    for (const auto &deck : blueprint.at("decks"))
      for (const auto &module : deck.at("modules"))
        if (module.contains("craft") && module.at("craft").is_object()) {
          require(module.at("craft").at("name") == "Child", "migrated craft name must trim");
          child_found = true;
        }
    require(child_found, "migrated carrier must retain craft");
    const auto again = import_definition(canonical_json(imported.value->definition), active, schema);
    require(again.ok() && again.value->definition == imported.value->definition &&
                again.value->migration.changes.empty(),
            "v3 normalized names must migrate once");
  });

  suite.run("F22 blank factory defaults use the same normalized cap", [&] {
    for (const auto &[raw, expected, maximum] :
         std::vector<std::tuple<std::string, std::string, std::size_t>>{
             {"  e\u0301  ", "e\u0301", 1}, {"", "Unnamed design", 14},
             {" \u00A0 ", "Unnamed design", 14}}) {
      auto data = active.data();
      data["technicalLimits"]["maxBlueprintNameCharacters"] = maximum;
      data["defaults"]["shipName"] = raw;
      data["defaults"]["stationName"] = raw;
      const auto loaded = load_rules(data.dump(), schema);
      require(loaded.ok(), "normalized defaults must fit the exact cap");
      for (const auto type : {BlankType::ship, BlankType::station}) {
        const auto design = blank_blueprint(*loaded.value, type);
        require(design.at("name") == expected, "blank factory must normalize configured name");
        accepted(design, *loaded.value, schema);
      }
      if (maximum == 14) {
        data["technicalLimits"]["maxBlueprintNameCharacters"] = 13;
        const auto rejected = load_rules(data.dump(), schema);
        require(!rejected.ok() && issue(rejected.issues, "invalid_rules", "/defaults/shipName") &&
                    issue(rejected.issues, "invalid_rules", "/defaults/stationName"),
                "fallback too long must reject both default paths");
      }
    }
  });

  suite.run("F22 factory selects each normalized default independently", [&] {
    auto data = active.data();
    data["technicalLimits"]["maxBlueprintNameCharacters"] = 14;
    data["defaults"]["shipName"] = "";
    data["defaults"]["stationName"] = "  Station  ";
    const auto loaded = load_rules(data.dump(), schema);
    require(loaded.ok(), "distinct design defaults must both load");
    const auto ship = blank_blueprint(*loaded.value, BlankType::ship);
    const auto station = blank_blueprint(*loaded.value, BlankType::station);
    require(ship.at("name") == "Unnamed design" && ship.at("buildType") == "ship",
            "blank ship uses only its own normalized default");
    require(station.at("name") == "Station" && station.at("buildType") == "station",
            "blank station uses only its own normalized default");
    for (const auto &key : {"shipName", "stationName"}) {
      auto invalid = data;
      invalid["defaults"][key] = "  \t  ";
      const auto rejected = load_rules(invalid.dump(), schema);
      require(!rejected.ok() && issue(rejected.issues, "invalid_rules",
                                      "/defaults/" + std::string(key)),
              "factory rule defaults must still reject C0 controls");
    }
  });

  return suite.finish();
}
