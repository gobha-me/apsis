#include "internal.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <stdexcept>
#include <tuple>

namespace apsis::shipyard {
void to_json(Json& json, const Issue& issue) {
    json = {{"code", issue.code}, {"severity", issue.severity},
            {"message", issue.message}, {"path", issue.path}, {"details", issue.details}};
}
void sort_issues(std::vector<Issue>& issues) {
    std::stable_sort(issues.begin(), issues.end(), [](const Issue& a, const Issue& b) {
        return std::tie(a.path, a.code, a.severity) < std::tie(b.path, b.code, b.severity);
    });
}
namespace detail {
void add_issue(std::vector<Issue>& issues, Issue issue) {
    if (issues.size() < maxIssues - 1) {
        issues.push_back(std::move(issue));
        return;
    }
    if (issues.size() < maxIssues) {
        issues.push_back({"issues_truncated", "error",
                          "Issue limit reached; further checks and issues were dropped.",
                          "", {{"limit", maxIssues}, {"suppressedAtLeast", 1}}});
    }
    // The replaced diagnostic is suppressed; the unchecked remainder is not
    // counted. Never traverse the remainder just to calculate an exact total.
    throw IssueLimitReached{};
}
Issue error(std::string code, std::string message, std::string path) {
    return {std::move(code), "error", std::move(message), std::move(path), Json::object()};
}
std::string pointer_token(std::string_view token) {
    std::string out;
    for (const char c : token) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out += c;
    }
    return out;
}
std::size_t character_count(std::string_view utf8) {
    // parse_json has already checked UTF-8. Count Unicode scalar values rather
    // than bytes, without trimming, normalization, or grapheme rewriting.
    return static_cast<std::size_t>(std::count_if(utf8.begin(), utf8.end(), [](unsigned char c) {
        return (c & 0xc0) != 0x80;
    }));
}
} // namespace detail

namespace {
bool integral_token(std::string_view token) {
    const auto exponent_position = token.find_first_of("eE");
    const auto significand = token.substr(0, exponent_position);
    const auto last_digit = significand.find_last_of("123456789");
    if (last_digit == std::string_view::npos) return true;

    // The SAX lexer's token may use the locale's decimal separator.
    const auto digits = significand.starts_with('-') ? significand.substr(1) : significand;
    const auto point = digits.find_first_not_of("0123456789");
    const auto integral_end = point == std::string_view::npos ? significand.size()
        : point + static_cast<std::size_t>(significand.starts_with('-'));
    // The exponent must move the decimal point past the last nonzero digit.
    auto minimum_exponent = static_cast<std::ptrdiff_t>(last_digit) -
        static_cast<std::ptrdiff_t>(integral_end);
    if (last_digit < integral_end) ++minimum_exponent;
    if (exponent_position == std::string_view::npos) return minimum_exponent <= 0;
    auto exponent = token.substr(exponent_position + 1);
    if (exponent.starts_with('+')) exponent.remove_prefix(1);
    std::ptrdiff_t shift = 0;
    const auto parsed = std::from_chars(exponent.data(), exponent.data() + exponent.size(), shift);
    if (parsed.ec == std::errc::result_out_of_range) return !exponent.starts_with('-');
    return shift >= minimum_exponent;
}

// The callback DOM parser rescans an object's parent after every object end.
// The plain SAX DOM builder appends directly, keeping arrays of objects linear.
class CheckedDomParser : public nlohmann::detail::json_sax_dom_parser<Json> {
    using Base = nlohmann::detail::json_sax_dom_parser<Json>;
public:
    CheckedDomParser(Json& result, InputLimits limits, detail::RoundedFractions* rounded_fractions)
        : Base(result), root_(result), limits_(limits), rounded_fractions_(rounded_fractions) {}

    bool start_object(std::size_t elements) {
        start_container();
        keys_.emplace_back();
        const auto started = Base::start_object(elements);
        track_container();
        return started;
    }
    bool end_object() {
        keys_.pop_back();
        end_container();
        return Base::end_object();
    }
    bool start_array(std::size_t elements) {
        start_container();
        const auto started = Base::start_array(elements);
        track_container();
        return started;
    }
    bool end_array() {
        end_container();
        return Base::end_array();
    }
    bool key(string_t& value) {
        const auto [key, inserted] = keys_.back().insert(value);
        if (!inserted)
            throw detail::error("duplicate_key", "Duplicate JSON object key.");
        key_ = &*key;
        return Base::key(value);
    }
    bool number_float(number_float_t value, const string_t& token) {
        if (!std::isfinite(value))
            throw detail::error("invalid_number", "JSON numbers must be finite.");
        const auto accepted = Base::number_float(value, token);
        if (!containers_.empty() && containers_.back()->is_object() &&
            std::trunc(value) == value && !integral_token(token)) {
            // Object property addresses stay valid when enclosing arrays grow
            // and when the owning JSON value moves out of the parser.
            rounded_fractions_->push_back(&containers_.back()->at(*key_));
        }
        return accepted;
    }
private:
    void start_container() {
        if (++nesting_ > limits_.maxNesting)
            throw detail::error("resource_limit", "JSON exceeds the operational nesting limit.");
    }
    void track_container() {
        if (!rounded_fractions_) return;
        const Json* container = &root_;
        if (!containers_.empty()) {
            const auto& parent = *containers_.back();
            container = parent.is_object() ? &parent.at(*key_) : &parent.back();
        }
        containers_.push_back(container);
    }
    void end_container() {
        --nesting_;
        if (rounded_fractions_) containers_.pop_back();
    }
    const Json& root_;
    InputLimits limits_;
    detail::RoundedFractions* rounded_fractions_;
    std::size_t nesting_ = 0;
    std::vector<std::set<std::string>> keys_;
    std::vector<const Json*> containers_;
    const std::string* key_ = nullptr;
};

Result<Json> parse_bytes(std::string_view bytes, InputLimits limits,
                         detail::RoundedFractions* rounded_fractions) {
    if (bytes.size() > limits.maxBytes)
        return {std::nullopt, {detail::error("resource_limit", "JSON exceeds the operational byte limit.")}};
    try {
        Json result;
        CheckedDomParser parser(result, limits, rounded_fractions);
        if (!Json::sax_parse(bytes.begin(), bytes.end(), &parser))
            return {std::nullopt, {detail::error("invalid_json", "Expected strict UTF-8 JSON.")}};
        return {std::move(result), {}};
    } catch (const Issue& issue) {
        return {std::nullopt, {issue}};
    } catch (const Json::out_of_range&) {
        return {std::nullopt, {detail::error("invalid_number", "JSON number is outside the finite numeric range.")}};
    } catch (const Json::exception&) {
        // Parser diagnostics can contain input contents; keep those private.
        return {std::nullopt, {detail::error("invalid_json", "Expected strict UTF-8 JSON.")}};
    }
}
} // namespace

Result<Json> parse_json(std::string_view bytes, InputLimits limits) {
    return parse_bytes(bytes, limits, nullptr);
}

Result<Json> detail::parse_json_with_rounded_fractions(std::string_view bytes, InputLimits limits,
                                                        RoundedFractions& rounded_fractions) {
    auto parsed = parse_bytes(bytes, limits, &rounded_fractions);
    if (parsed.ok())
        std::sort(rounded_fractions.begin(), rounded_fractions.end(), std::less<const Json*>{});
    else rounded_fractions.clear();
    return parsed;
}

namespace {
void canonical_check(Json& value) {
    if (value.is_number_float()) {
        const double number = value.get<double>();
        if (!std::isfinite(number)) throw std::invalid_argument("Cannot serialize a nonfinite number.");
        if (number == 0) value = 0.0;
    } else if (value.is_structured()) {
        for (auto& child : value) canonical_check(child);
    }
}
} // namespace
std::string canonical_json(const Json& value) {
    auto normalized = value;
    canonical_check(normalized);
    return normalized.dump(-1, ' ', false, Json::error_handler_t::strict);
}
} // namespace apsis::shipyard
