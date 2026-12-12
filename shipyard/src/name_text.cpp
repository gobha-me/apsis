#include "internal.hpp"

#include <utf8proc.h>

#include <algorithm>
#include <array>

namespace apsis::shipyard::detail {
std::size_t grapheme_count(std::string_view utf8) {
    // The public parser already checked UTF-8 and bounded its byte length.
    auto* bytes = reinterpret_cast<const utf8proc_uint8_t*>(utf8.data());
    auto remaining = static_cast<utf8proc_ssize_t>(utf8.size());
    std::size_t count = 0;
    // A virtual control before the string guarantees the initial GB1 boundary
    // (GB4), including leading combining marks, without changing its bytes.
    utf8proc_int32_t previous = 0;
    utf8proc_int32_t state = 0;
    while (remaining > 0) {
        utf8proc_int32_t current = 0;
        const auto width = utf8proc_iterate(bytes, remaining, &current);
        count += static_cast<std::size_t>(utf8proc_grapheme_break_stateful(previous, current, &state));
        bytes += width;
        remaining -= width;
        previous = current;
    }
    return count;
}
std::string normalize_design_name(std::string_view utf8) {
    using namespace std::literals;
    // ECMAScript trim margins from the prototype, excluding C0 controls.
    // Trim whole UTF-8 sequences; keep interior bytes and all other scalars.
    constexpr std::array spaces{
        " "sv, "\xc2\xa0"sv, "\xe1\x9a\x80"sv,
        "\xe2\x80\x80"sv, "\xe2\x80\x81"sv, "\xe2\x80\x82"sv,
        "\xe2\x80\x83"sv, "\xe2\x80\x84"sv, "\xe2\x80\x85"sv,
        "\xe2\x80\x86"sv, "\xe2\x80\x87"sv, "\xe2\x80\x88"sv,
        "\xe2\x80\x89"sv, "\xe2\x80\x8a"sv, "\xe2\x80\xa8"sv,
        "\xe2\x80\xa9"sv, "\xe2\x80\xaf"sv, "\xe2\x81\x9f"sv,
        "\xe3\x80\x80"sv, "\xef\xbb\xbf"sv};
    for (;;) {
        const auto margin = std::find_if(spaces.begin(), spaces.end(),
            [utf8](std::string_view space) { return utf8.starts_with(space); });
        if (margin == spaces.end()) break;
        utf8.remove_prefix(margin->size());
    }
    for (;;) {
        const auto margin = std::find_if(spaces.begin(), spaces.end(),
            [utf8](std::string_view space) { return utf8.ends_with(space); });
        if (margin == spaces.end()) break;
        utf8.remove_suffix(margin->size());
    }
    if (utf8.empty()) return "Unnamed design";
    return std::string(utf8);
}
} // namespace apsis::shipyard::detail
