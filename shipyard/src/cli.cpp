#include "headless.hpp"
#include "headless_assets.hpp"

#include <cerrno>
#include <charconv>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace apsis::shipyard::headless {
namespace {
namespace fs = std::filesystem;

struct Options {
    Settings settings;
    fs::path assets;
    std::optional<fs::path> rules;
    std::optional<std::string> rulesSha;
    std::optional<fs::path> output;
    std::optional<std::string> input;
    std::string bind = "127.0.0.1";
    int port = 8080;
};

std::size_t number(std::string_view value, std::size_t minimum, std::size_t maximum) {
    std::size_t result = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
        result < minimum || result > maximum) throw std::invalid_argument("Numeric option is outside its supported range.");
    return result;
}

Options options(int argc, char** argv, bool service, bool rendering) {
    Options result;
    const auto executable = fs::read_symlink("/proc/self/exe");
    const auto installed = executable.parent_path() / install_assets;
    result.assets = fs::is_directory(installed) ? installed : fs::path(source_assets);
    std::map<std::string_view, bool> seen;
    for (int i = 2; i < argc; i += 2) {
        const std::string_view key = argv[i];
        if (i + 1 == argc || !seen.emplace(key, true).second)
            throw std::invalid_argument("Each option requires one value and may appear once.");
        const std::string_view value = argv[i + 1];
        if (key == "--assets") result.assets = value;
        else if (key == "--rules") result.rules = value;
        else if (key == "--rules-sha256") result.rulesSha = value;
        else if (key == "--input" && !service) result.input = value;
        else if (key == "--output-dir" && rendering) result.output = value;
        else if (key == "--bind" && service) result.bind = value;
        else if (key == "--port" && service) result.port = static_cast<int>(number(value, 1, 65535));
        else if (key == "--max-input-bytes") result.settings.input.maxBytes = number(value, 2, InputLimits{}.maxBytes);
        else if (key == "--max-nesting") result.settings.input.maxNesting = number(value, 1, InputLimits{}.maxNesting);
        else if (key == "--max-output-bytes") result.settings.outputBytes = number(value, 1024, 64 * 1024 * 1024);
        else if (key == "--max-render-pixels")
            result.settings.render.maxTotalPixels = number(value, 1, RenderLimits{}.maxTotalPixels);
        else if (key == "--request-timeout-ms" && service)
            result.settings.timeout = std::chrono::milliseconds(number(value, 1, 60000));
        else throw std::invalid_argument("Unknown or inapplicable Shipyard option.");
    }
    if (service && result.rules && !result.rulesSha)
        throw std::invalid_argument("Serving replacement rules requires --rules-sha256.");
    return result;
}

void write_artifacts(const fs::path& directory, const std::vector<RenderArtifact>& artifacts) {
    fs::create_directories(directory);
    std::vector<fs::path> created;
    created.reserve(artifacts.size());
    try {
        for (const auto& artifact : artifacts) {
            auto file = directory / artifact.filename;
            const int handle = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
            if (handle < 0) throw std::runtime_error("Could not create a new render artifact.");
            created.push_back(std::move(file));
            std::size_t sent = 0;
            while (sent < artifact.bytes.size()) {
                const auto count = write(handle, artifact.bytes.data() + sent, artifact.bytes.size() - sent);
                if (count < 0 && errno == EINTR) continue;
                if (count <= 0) break;
                sent += static_cast<std::size_t>(count);
            }
            if (close(handle) != 0 || sent < artifact.bytes.size())
                throw std::runtime_error("Could not finish writing a render artifact.");
        }
    } catch (...) {
        for (const auto& file : created) {
            std::error_code ignored;
            fs::remove(file, ignored);
        }
        throw;
    }
}

int status_code(const Reply& reply) {
    if (reply.status == 200) return reply.envelope.at("pass") == true ? 0 : 1;
    if (reply.status < 500) return 2;
    return 3;
}

int emit(Reply reply) {
    std::cout << reply.envelope.dump() << '\n';
    return status_code(reply);
}
} // namespace
} // namespace apsis::shipyard::headless

int main(int argc, char** argv) {
    using namespace apsis::shipyard;
    using namespace apsis::shipyard::headless;
    const std::string_view command = argc > 1 ? argv[1] : "";
    if (command == "--help" && argc == 2) {
        std::cerr << "Usage: shipyard {build|validate|perf|dock|render|selftest|serve} [options]\n"
                     "Read an operation request with --input FILE or --input - (default: stdin).\n"
                     "See Shipyard README for request shapes, output and service options.\n";
        return 0;
    }
    const auto op = operation(command);
    const bool service = command == "serve";
    if (!op && !service)
        return emit(failure(400, "", nullptr, "usage_error", "Expected a Shipyard operation or serve."));

    std::optional<Assets> assets;
    try {
        const auto config = options(argc, argv, service, op == Operation::render);
        if (op == Operation::render && !config.output)
            return emit(failure(400, command, nullptr, "usage_error", "Render requires --output-dir."));
        try {
            assets.emplace(load_assets(config.assets, config.rules, config.rulesSha));
        } catch (const std::exception&) {
            return emit(failure(config.rules && !service ? 422 : 500, command, nullptr, "asset_error",
                                "Could not load and verify Shipyard rules or assets."));
        }
        if (service) return serve(*assets, config.settings, config.bind, config.port);

        std::string bytes;
        try {
            if (!config.input && op == Operation::selftest) bytes = "{}";
            else if (!config.input || *config.input == "-") bytes = read_bytes(std::cin, config.settings.input.maxBytes);
            else {
                std::ifstream input(*config.input, std::ios::binary);
                if (!input) throw std::runtime_error("Could not open input.");
                bytes = read_bytes(input, config.settings.input.maxBytes);
            }
        } catch (const std::length_error&) {
            return emit(failure(413, command, &assets->rules, "resource_limit", "Request exceeds the operational byte limit."));
        } catch (const std::exception&) {
            return emit(failure(400, command, &assets->rules, "input_error", "Could not read the input stream."));
        }
        auto reply = execute(*op, bytes, *assets, config.settings);
        const auto encoded = encode(reply, *op, *assets, config.settings, false);
        if (reply.status == 200 && !reply.artifacts.empty())
            write_artifacts(*config.output, reply.artifacts);
        std::cout << encoded << '\n';
        return status_code(reply);
    } catch (const std::invalid_argument& error) {
        return emit(failure(400, command, nullptr, "usage_error", error.what()));
    } catch (const std::exception&) {
        return emit(failure(500, command, assets ? &assets->rules : nullptr, "internal_error",
                            "Shipyard could not complete the operation."));
    }
}
