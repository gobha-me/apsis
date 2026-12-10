#pragma once

#include "dock_test_support.hpp"

namespace holds_test {
using namespace dock_test;

inline Json hold(int first = 0, int last = 2, int x = 8, int y = 5, int w = 3, int h = 4) {
  return {{"x", x}, {"y", y}, {"w", w}, {"h", h},
          {"firstDeck", first}, {"lastDeck", last}};
}

inline Json volume(int count = 3, int ladder_x = 7, int ladder_y = 6,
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

inline const Json &finding(const Json &report, std::string_view code, std::string_view path) {
  for (const auto &item : report.at("issues"))
    if (item.at("code") == code && item.at("path") == path) {
      require(item.at("severity") == "error" && !item.at("message").get<std::string>().empty(),
              "Hold failures retain readable structured errors");
      return item;
    }
  throw std::runtime_error("Missing " + std::string(code) + " at " + std::string(path) + ": " + report.dump());
}

inline void accepted(const Json &input, const RulesSnapshot &active, const SchemaSet &schema) {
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

inline void fill(Json &design, int deck, int x, int y, int w, int h) {
  for (int a = x; a < x + w; ++a)
    for (int b = y; b < y + h; ++b)
      design["decks"][deck]["floors"][std::to_string(a) + "," + std::to_string(b)] = true;
}

} // namespace holds_test
