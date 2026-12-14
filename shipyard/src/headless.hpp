#pragma once

#include <apsis/shipyard/render.hpp>

#include <chrono>
#include <optional>

namespace apsis::shipyard::headless {
enum class Operation { build, validate, perf, dock, render, selftest };
std::optional<Operation> operation(std::string_view name);
std::string_view name(Operation op);

struct Settings {
    InputLimits input;
    RenderLimits render;
    std::size_t outputBytes = 16 * 1024 * 1024;
    std::chrono::milliseconds timeout{5000};
};

struct Assets {
    SchemaSet schemas;
    RulesSnapshot rules;
    std::map<std::string, std::string, std::less<>> stock;
};

Assets load_assets(const std::filesystem::path& root,
                   const std::optional<std::filesystem::path>& rules_file,
                   const std::optional<std::string>& rules_sha);
std::string read_bytes(std::istream& source, std::size_t limit);

struct Reply {
    int status;
    Json envelope;
    std::vector<RenderArtifact> artifacts;
};
Reply failure(int status, std::string_view op, const RulesSnapshot* rules,
              std::string code, std::string message, std::string path = {});
Reply execute(Operation op, std::string_view bytes, const Assets& assets, const Settings& settings);
std::string encode(Reply& reply, Operation op, const Assets& assets, const Settings& settings,
                   bool inline_artifacts);
int serve(const Assets& assets, const Settings& settings, const std::string& bind, int port);
} // namespace apsis::shipyard::headless
