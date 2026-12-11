#include <apsis/shipyard/generator.hpp>
#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/validator.hpp>

#include <algorithm>
#include <array>

namespace apsis::shipyard {
namespace {
struct Part {
    std::string_view id;
    std::int64_t width;
    std::int64_t height;
    std::size_t rotation;
};

Json failure(const RulesSnapshot& rules, std::string code, std::string message, std::string path) {
    return {{"schema", "apsis-shipyard-result-v1"}, {"operation", "build"},
        {"status", "FAIL"}, {"pass", false}, {"rulesVersion", rules.version()},
        {"rulesSha256", rules.sha256()}, {"data", nullptr},
        {"issues", Json::array({Issue{std::move(code), "error", std::move(message), std::move(path)}})}};
}

std::optional<Part> part_for(const Json& rules, std::string_view id, int dx, int dy) {
    const auto& parts = rules.at("parts");
    const auto part = std::ranges::find_if(parts, [id](const Json& item) { return item.at("id") == id; });
    if (part == parts.end()) return std::nullopt;

    const auto& rotations = rules.at("rotations");
    const auto rotation = std::ranges::find_if(rotations, [dx, dy](const Json& item) {
        return item.at("dx") == dx && item.at("dy") == dy;
    });
    return Part{id, part->at(dx == 0 ? "w" : "h").get<std::int64_t>(),
        part->at(dx == 0 ? "h" : "w").get<std::int64_t>(),
        static_cast<std::size_t>(rotation - rotations.begin())};
}

void lay_floor(Json& floors, std::int64_t x, std::int64_t y,
               std::int64_t width, std::int64_t height) {
    for (auto row = y; row < y + height; ++row) {
        for (auto col = x; col < x + width; ++col) {
            floors[std::to_string(col) + ',' + std::to_string(row)] = true;
        }
    }
}
} // namespace

Json generate_station(std::uint64_t seed, std::uint32_t version,
                      const RulesSnapshot& rules, const SchemaSet& schemas, InputLimits limits) {
    if (version != station_generator_version) {
        return failure(rules, "unsupported_generator_version",
                       "The station generator supports version 1.", "/version");
    }

    const auto& active = rules.data();
    if (active.at("limits").at("minDecks") != 1) {
        return failure(rules, "generator_rules", "This station layout needs a one-deck design.", "");
    }

    const auto airlock = part_for(active, "airlock", -1, 0);
    if (!airlock) {
        return failure(rules, "generator_rules", "The layout needs the airlock part.", "");
    }
    // Version 1 picks an amenity and positions the three systems along one corridor.
    constexpr std::array<std::string_view, 3> amenities{"cargo", "habitation", "serviceShop"};
    std::array rooms{std::string_view{"stationControl"}, std::string_view{"reactor"},
                     std::string_view{"lifeSupport"}, amenities[seed % amenities.size()]};
    const auto offset = static_cast<std::ptrdiff_t>((seed / amenities.size()) % rooms.size());
    std::rotate(rooms.begin(), rooms.begin() + offset, rooms.end());

    std::array<Part, rooms.size()> layout{};
    auto width = airlock->width;
    auto hall_y = airlock->height - 1;
    auto floor_area = airlock->width * airlock->height;
    for (std::size_t slot = 0; slot < rooms.size(); ++slot) {
        const auto part = part_for(active, rooms[slot], 0, 1);
        if (!part) {
            return failure(rules, "generator_rules",
                           "The layout needs the " + std::string(rooms[slot]) + " part.", "");
        }
        layout[slot] = *part;
        width += part->width;
        hall_y = std::max(hall_y, part->height);
        floor_area += part->width * part->height;
    }

    const auto& grid = active.at("grid");
    if (width > grid.at("w").get<std::int64_t>() || hall_y >= grid.at("h").get<std::int64_t>()) {
        return failure(rules, "generator_rules", "The station layout exceeds the active grid.", "");
    }
    const auto hall_width = width - airlock->width;
    floor_area += hall_width;
    // Each JSON floor entry uses at least ten bytes, even with single-digit coordinates.
    if (static_cast<std::uint64_t>(floor_area) > limits.maxBytes / 10) {
        return failure(rules, "generator_input_limit", "The station exceeds the input byte limit.", "");
    }

    auto blueprint = blank_blueprint(rules, BlankType::station);
    blueprint["name"] = "Station " + std::to_string(seed);
    auto& deck = blueprint.at("decks").at(0);
    auto& modules = deck.at("modules");
    auto& floors = deck.at("floors");
    std::uint64_t next_id = 1;
    const auto place = [&](const Part& part, std::int64_t x, std::int64_t y) {
        lay_floor(floors, x, y, part.width, part.height);
        modules.push_back({{"id", next_id++}, {"type", part.id}, {"x", x}, {"y", y}, {"r", part.rotation}});
    };
    place(*airlock, 0, hall_y - airlock->height + 1);
    lay_floor(floors, airlock->width, hall_y, hall_width, 1);
    auto x = airlock->width;
    for (const auto& room : layout) {
        place(room, x, hall_y - room.height);
        x += room.width;
    }
    blueprint["nextId"] = next_id;

    auto report = validate(canonical_json(blueprint), rules, schemas, {}, limits);
    report["operation"] = "build";
    return report;
}
} // namespace apsis::shipyard
