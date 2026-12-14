#include "headless.hpp"
#include "headless_assets.hpp"

#include <apsis/shipyard/perf.hpp>
#include <apsis/shipyard/validator.hpp>
#include <openssl/evp.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace apsis::shipyard::headless {
namespace {
constexpr std::array<std::string_view, 6> names{"build", "validate", "perf", "dock", "render", "selftest"};
constexpr std::array<std::string_view, 5> stock_ids{
    "wren", "skiff", "kestrel-tender", "wayfarer-anchorage", "rustbucket"};

std::string read_file(const std::filesystem::path& path, std::size_t limit = InputLimits{}.maxBytes) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Could not open Shipyard input or installed asset.");
    return read_bytes(file, limit);
}

std::string sha256(std::string_view bytes) {
    std::array<unsigned char, 32> digest{};
    unsigned length = 0;
    if (EVP_Digest(bytes.data(), bytes.size(), digest.data(), &length, EVP_sha256(), nullptr) != 1 ||
        length != digest.size()) throw std::runtime_error("Could not hash installed asset.");
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    result.reserve(digest.size() * 2);
    for (auto byte : digest) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

Json envelope(std::string_view op, bool pass, const RulesSnapshot* rules, Json issues, Json data = nullptr) {
    return {{"schema", "apsis-shipyard-result-v1"}, {"operation", op}, {"status", pass ? "PASS" : "FAIL"},
            {"pass", pass}, {"rulesVersion", rules ? Json(rules->version()) : Json(nullptr)},
            {"rulesSha256", rules ? Json(rules->sha256()) : Json(nullptr)},
            {"issues", std::move(issues)}, {"data", std::move(data)}};
}

struct ShapeError {
    const char* path;
    const char* message;
};

void members(const Json& value, std::initializer_list<std::string_view> allowed, const char* path = "") {
    if (!value.is_object() || std::ranges::any_of(value.items(), [&](const auto& entry) {
        return std::ranges::find(allowed, entry.key()) == allowed.end();
    })) throw ShapeError{path, "Expected a request object with only the documented fields."};
}

const Json& required(const Json& object, const char* key, const char* path) {
    const auto it = object.find(key);
    if (it == object.end()) throw ShapeError{path, "A required request field is missing."};
    return *it;
}

template<class T>
T unsigned_value(const Json& value, const char* path) {
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > std::numeric_limits<T>::max())
        throw ShapeError{path, "Expected an unsigned integer in range."};
    return value.get<T>();
}

void whitespace(std::string_view& text) {
    text.remove_prefix(std::min(text.find_first_not_of(" \t\r\n"), text.size()));
}

std::string_view take_value(std::string_view& text) {
    // The entire request already passed the strict parser. Find the original
    // byte span without normalizing numeric tokens before the importer sees them.
    whitespace(text);
    std::size_t depth = 0;
    bool quoted = false;
    std::size_t end = 0;
    for (; end < text.size(); ++end) {
        const char ch = text[end];
        if (quoted) {
            if (ch == '\\') ++end;
            else if (ch == '"') quoted = false;
        } else if (ch == '"') {
            quoted = true;
        } else if (ch == '{' || ch == '[') {
            ++depth;
        } else if (ch == '}' || ch == ']') {
            if (depth == 0) break;
            --depth;
        } else if (depth == 0 && (ch == ',' || ch == ':')) {
            break;
        }
    }
    const auto value = text.substr(0, end);
    text.remove_prefix(end);
    return value;
}

std::string_view field_bytes(std::string_view text, std::string_view key) {
    whitespace(text);
    // The JSON parser also accepts a UTF-8 byte order mark at the start.
    if (text.starts_with("\xef\xbb\xbf")) {
        text.remove_prefix(3);
        whitespace(text);
    }
    text.remove_prefix(1);
    do {
        const auto raw_key = take_value(text);
        text.remove_prefix(1);
        const auto raw_value = take_value(text);
        if (Json::parse(raw_key).get<std::string>() == key) return raw_value;
        if (text.front() != ',') break;
        text.remove_prefix(1);
    } while (!text.empty());
    throw std::logic_error("Validated request field could not be located.");
}

int core_status(Operation op, const Json& result) {
    if (result.at("pass") == true) return 200;
    bool bad_input = false;
    for (const auto& issue : result.at("issues")) {
        const auto& code = issue.at("code").get_ref<const std::string&>();
        if (code == "resource_limit" || code == "render_resource_limit" || code == "issues_truncated" ||
            code == "structure_resource_limit") return 413;
        if (code == "render_encoding") return 500;
        if (code == "schema_error" || code == "unsupported_schema" || code == "unsupported_version" ||
            code == "field_limit" || code == "carry_depth" || code == "deck_limit" ||
            code == "grid_capacity" || code == "invalid_id" || code == "invalid_next_id" ||
            code == "invalid_render_options" || code == "render_resolution" || code == "invalid_load" || code == "invalid_text" ||
            code == "invalid_build_type" || code == "invalid_carried_build_type" ||
            code == "invalid_coordinate" || code == "invalid_part_type" || code == "invalid_rotation" ||
            code == "invalid_interface" || code == "invalid_carrier" || code == "invalid_number" ||
            code == "formula_error") bad_input = true;
    }
    if (result.at("data").is_null() && (bad_input || (op != Operation::dock && op != Operation::render)))
        return 422;
    return 200;
}

Reply evaluated(Operation op, Json result, std::vector<RenderArtifact> artifacts = {}) {
    result["operation"] = name(op);
    const int status = core_status(op, result);
    return {status, std::move(result), std::move(artifacts)};
}

Reply selftest(const Assets& assets) {
    Json cases = Json::array();
    std::vector<Issue> issues;
    for (const auto id : stock_ids) {
        const auto result = validate(assets.stock.at(std::string(id)), assets.rules, assets.schemas);
        const bool expected = id != "rustbucket";
        const bool actual = result.at("pass").get<bool>();
        const bool missing_airlock = std::ranges::any_of(result.at("issues"), [](const auto& issue) {
            return issue.at("code") == "missing_airlock" && issue.at("severity") == "error";
        });
        const bool match = !result.at("data").is_null() && expected == actual && (expected || missing_airlock);
        cases.push_back({{"id", id}, {"expected", expected ? "PASS" : "FAIL"},
                         {"actual", actual ? "PASS" : "FAIL"}, {"pass", match},
                         {"issues", result.at("issues")}});
        if (!match) issues.push_back({"selftest_mismatch", "error", "Installed example differs from its expectation.",
                                      "/cases/" + std::to_string(cases.size() - 1)});
    }
    sort_issues(issues);
    return {200, envelope(name(Operation::selftest), issues.empty(), &assets.rules, issues,
                          {{"suiteVersion", "apsis-shipyard-v4-1"}, {"cases", std::move(cases)}}), {}};
}

Reply dispatch(Operation op, std::string_view bytes, const Json& request,
               const Assets& assets, const Settings& settings) {
    const auto& [schemas, rules, stock] = assets;
    if (op == Operation::selftest) {
        members(request, {});
        return selftest(assets);
    }
    if (op == Operation::dock) {
        members(request, {"host", "visitor", "target"});
        const auto& target = required(request, "target", "/target");
        members(target, {"deckIndex", "moduleId"}, "/target");
        const auto deck = unsigned_value<std::size_t>(required(target, "deckIndex", "/target/deckIndex"),
                                                      "/target/deckIndex");
        const auto module = unsigned_value<std::uint64_t>(required(target, "moduleId", "/target/moduleId"),
                                                          "/target/moduleId");
        required(request, "host", "/host");
        required(request, "visitor", "/visitor");
        return evaluated(op, dock(field_bytes(bytes, "host"), deck, module, field_bytes(bytes, "visitor"),
                                  rules, schemas, {}, settings.input));
    }
    std::string generated;
    auto definition = bytes;
    if (request.is_object() && !request.contains("schema")) {
        if (op == Operation::build && request.size() == 1) {
            if (const auto id = request.find("stock"); id != request.end()) {
                if (!id->is_string()) throw ShapeError{"/stock", "Expected an installed stock identifier."};
                const auto known = stock.find(id->get_ref<const std::string&>());
                if (known == stock.end()) throw ShapeError{"/stock", "Unknown installed stock identifier."};
                return evaluated(op, perf(known->second, rules, schemas, {}, settings.input));
            }
            if (const auto config = request.find("blank"); config != request.end()) {
                members(*config, {"buildType"}, "/blank");
                const auto type = config->value("buildType", Json("ship"));
                if (type != "ship" && type != "station")
                    throw ShapeError{"/blank/buildType", "Expected ship or station."};
                generated = canonical_json(blank_blueprint(rules, type == "station" ? BlankType::station : BlankType::ship));
                definition = generated;
            }
            if (request.contains("generator")) return failure(501, name(op), &rules, "unsupported_operation",
                                                               "Procedural station generation is unavailable.", "/generator");
        }
        if (generated.empty()) {
            if (op == Operation::perf) members(request, {"definition", "loads"});
            else if (op == Operation::render) members(request, {"definition", "options"});
            else members(request, {"definition"});
            required(request, "definition", "/definition");
            definition = field_bytes(bytes, "definition");
        }
    }
    if (op == Operation::validate) return evaluated(op, validate(definition, rules, schemas, {}, settings.input));
    if (op == Operation::render) {
        RenderOptions options;
        if (definition.data() != bytes.data() && request.contains("options")) {
            const auto& supplied = request.at("options");
            members(supplied, {"width", "height", "labels"}, "/options");
            if (supplied.contains("width")) options.width = unsigned_value<std::uint32_t>(supplied.at("width"), "/options/width");
            if (supplied.contains("height")) options.height = unsigned_value<std::uint32_t>(supplied.at("height"), "/options/height");
            if (supplied.contains("labels")) {
                if (!supplied.at("labels").is_boolean()) throw ShapeError{"/options/labels", "Expected a boolean."};
                options.labels = supplied.at("labels").get<bool>();
            }
        }
        auto result = render(definition, rules, schemas, options, settings.render, settings.input);
        return evaluated(op, std::move(result.envelope), std::move(result.artifacts));
    }
    LoadFractions loads;
    if (op == Operation::perf && definition.data() != bytes.data() && request.contains("loads")) {
        const auto& supplied = request.at("loads");
        members(supplied, {"cargo", "jumpFuel", "sublightFuel"}, "/loads");
        const auto fraction = [&](const char* key) -> std::optional<double> {
            const auto found = supplied.find(key);
            if (found == supplied.end()) return std::nullopt;
            if (!found->is_number()) throw ShapeError{"/loads", "Expected numeric load fractions."};
            return found->get<double>();
        };
        loads = {fraction("cargo"), fraction("jumpFuel"), fraction("sublightFuel")};
    }
    return evaluated(op, perf(definition, rules, schemas, loads, settings.input));
}
} // namespace

std::optional<Operation> operation(std::string_view text) {
    const auto match = std::ranges::find(names, text);
    if (match == names.end()) return std::nullopt;
    return static_cast<Operation>(match - names.begin());
}

std::string_view name(Operation op) { return names.at(static_cast<std::size_t>(op)); }

std::string read_bytes(std::istream& source, std::size_t limit) {
    std::string bytes;
    std::array<char, 8192> chunk{};
    while (source.read(chunk.data(), chunk.size()) || source.gcount() != 0) {
        const auto received = static_cast<std::size_t>(source.gcount());
        if (received > limit - bytes.size()) throw std::length_error("Input exceeds the operational byte limit.");
        bytes.append(chunk.data(), received);
    }
    if (!source.eof() || source.bad()) throw std::runtime_error("Could not read Shipyard input.");
    return bytes;
}

Assets load_assets(const std::filesystem::path& root,
                   const std::optional<std::filesystem::path>& rules_file,
                   const std::optional<std::string>& rules_sha) {
    std::map<std::string, std::string, std::less<>> stock;
    for (const auto& asset : installed_assets) {
        auto bytes = read_file(root / asset.path);
        if (sha256(bytes) != asset.sha) throw std::runtime_error("Installed Shipyard asset failed SHA-256 verification.");
        const std::string_view path(asset.path);
        if (path.starts_with("stock/")) stock.emplace(path.substr(6, path.size() - 11), std::move(bytes));
    }
    auto schemas = SchemaSet::load(root / "schemas");
    if (!schemas.ok()) throw std::runtime_error("Could not load installed Shipyard schemas.");
    const auto bytes = read_file(rules_file.value_or(root / installed_rules_path));
    auto rules = load_rules(bytes, *schemas.value);
    if (!rules.ok() || (rules_sha && *rules_sha != rules.value->sha256()) ||
        (!rules_file && rules.value->sha256() != installed_rules_sha))
        throw std::runtime_error("Could not validate or verify Shipyard rules.");
    return {std::move(*schemas.value), std::move(*rules.value), std::move(stock)};
}

Reply failure(int status, std::string_view op, const RulesSnapshot* rules,
              std::string code, std::string message, std::string path) {
    return {status, envelope(op, false, rules, std::vector<Issue>{
        {std::move(code), "error", std::move(message), std::move(path)}}), {}};
}

Reply execute(Operation op, std::string_view bytes, const Assets& assets, const Settings& settings) {
    if (bytes.size() > settings.input.maxBytes)
        return failure(413, name(op), &assets.rules, "resource_limit", "Request exceeds the operational byte limit.");
    auto parsed = parse_json(bytes.empty() && op == Operation::selftest ? "{}" : bytes, settings.input);
    if (!parsed.ok()) {
        const int status = parsed.issues.front().code == "resource_limit" ? 413 : 400;
        return {status, envelope(name(op), false, &assets.rules, parsed.issues), {}};
    }
    try {
        return dispatch(op, bytes, *parsed.value, assets, settings);
    } catch (const ShapeError& error) {
        return failure(422, name(op), &assets.rules, "schema_error", error.message, error.path);
    } catch (const std::length_error&) {
        return failure(413, name(op), &assets.rules, "resource_limit", "Request exceeds an operational allocation limit.");
    } catch (const std::exception&) {
        return failure(500, name(op), &assets.rules, "internal_error", "Shipyard could not complete the operation.");
    }
}

std::string encode(Reply& reply, Operation op, const Assets& assets, const Settings& settings,
                   bool inline_artifacts) {
    if (inline_artifacts && !reply.artifacts.empty()) {
        auto& metadata = reply.envelope.at("data").at("artifacts");
        std::size_t remaining = settings.outputBytes;
        for (std::size_t i = 0; i < reply.artifacts.size(); ++i) {
            const auto& bytes = reply.artifacts[i].bytes;
            const auto length = 4 * ((bytes.size() + 2) / 3);
            if (length > remaining) {
                reply = failure(413, name(op), &assets.rules, "resource_limit", "Result exceeds the operational byte limit.");
                return reply.envelope.dump();
            }
            remaining -= length;
            std::string base64(length + 1, '\0');
            EVP_EncodeBlock(reinterpret_cast<unsigned char*>(base64.data()), bytes.data(), static_cast<int>(bytes.size()));
            base64.resize(length);
            metadata[i]["base64"] = std::move(base64);
        }
    }
    auto encoded = reply.envelope.dump();
    if (encoded.size() <= settings.outputBytes) return encoded;
    reply = failure(413, name(op), &assets.rules, "resource_limit", "Result exceeds the operational byte limit.");
    return reply.envelope.dump();
}
} // namespace apsis::shipyard::headless
