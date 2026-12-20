#include "internal/unicode_width.h"

#include <algorithm>
#include <array>
#include <ranges>

namespace lcf::vterm::details {

namespace {

struct CodepointRange
{
    char32_t m_first;
    char32_t m_last;
};

constexpr char32_t k_replacement_char = U'\uFFFD';

// Compact sorted Unicode East Asian Wide / Fullwidth + common Emoji ranges (display width = 2).
constexpr std::array<CodepointRange, 48> k_wide_ranges {{
    {0x1100u, 0x115Fu}, {0x231Au, 0x231Bu}, {0x2329u, 0x232Au}, {0x23E9u, 0x23ECu},
    {0x23F0u, 0x23F0u}, {0x23F3u, 0x23F3u}, {0x25FDu, 0x25FEu}, {0x2614u, 0x2615u},
    {0x2648u, 0x2653u}, {0x267Fu, 0x267Fu}, {0x2693u, 0x2693u}, {0x26A1u, 0x26A1u},
    {0x26AAu, 0x26ABu}, {0x26BDu, 0x26BEu}, {0x26C4u, 0x26C5u}, {0x26CEu, 0x26CEu},
    {0x26D4u, 0x26D4u}, {0x26EAu, 0x26EAu}, {0x26F2u, 0x26F3u}, {0x26F5u, 0x26F5u},
    {0x26FAu, 0x26FAu}, {0x26FDu, 0x26FDu}, {0x2705u, 0x2705u}, {0x270Au, 0x270Bu},
    {0x2728u, 0x2728u}, {0x274Cu, 0x274Cu}, {0x274Eu, 0x274Eu}, {0x2753u, 0x2755u},
    {0x2757u, 0x2757u}, {0x2795u, 0x2797u}, {0x27B0u, 0x27B0u}, {0x27BFu, 0x27BFu},
    {0x2B1Bu, 0x2B1Cu}, {0x2B50u, 0x2B50u}, {0x2B55u, 0x2B55u}, {0x2E80u, 0x303Eu},
    {0x3041u, 0x33FFu}, {0x3400u, 0x4DBFu}, {0x4E00u, 0xA4CFu}, {0xA960u, 0xA97Cu},
    {0xAC00u, 0xD7A3u}, {0xF900u, 0xFAFFu}, {0xFE10u, 0xFE19u}, {0xFE30u, 0xFE6Bu},
    {0xFF01u, 0xFF60u}, {0xFFE0u, 0xFFE6u}, {0x1F300u, 0x1FAFFu}, {0x20000u, 0x3FFFDu},
}};

// Compact sorted Unicode Combining / Zero-Width / Variation Selector ranges (display width = 0).
constexpr std::array<CodepointRange, 22> k_zero_width_ranges {{
    {0x0300u, 0x036Fu}, {0x0483u, 0x0489u}, {0x0591u, 0x05BDu}, {0x05BFu, 0x05BFu},
    {0x05C1u, 0x05C2u}, {0x05C4u, 0x05C5u}, {0x05C7u, 0x05C7u}, {0x0610u, 0x061Au},
    {0x064Bu, 0x065Fu}, {0x0670u, 0x0670u}, {0x1AB0u, 0x1AFFu}, {0x1DC0u, 0x1DFFu},
    {0x200Bu, 0x200Fu}, {0x202Au, 0x202Eu}, {0x2060u, 0x206Fu}, {0x20D0u, 0x20FFu},
    {0xFE00u, 0xFE0Fu}, {0xFE20u, 0xFE2Fu}, {0xFEFFu, 0xFEFFu}, {0x1F3FBu, 0x1F3FFu},
    {0xE0001u, 0xE007Fu}, {0xE0100u, 0xE01EFu},
}};

template <std::size_t N>
constexpr bool ranges_are_sorted(const std::array<CodepointRange, N> & ranges) noexcept
{
    for (std::size_t i = 0u; i < N; ++i) {
        if (ranges[i].m_first > ranges[i].m_last) { return false; }
        if (i > 0u and ranges[i - 1u].m_last >= ranges[i].m_first) { return false; }
    }
    return true;
}

static_assert(ranges_are_sorted(k_wide_ranges));
static_assert(ranges_are_sorted(k_zero_width_ranges));

template <std::size_t N>
constexpr bool in_sorted_ranges(const std::array<CodepointRange, N> & ranges, char32_t codepoint) noexcept
{
    const auto it = std::ranges::lower_bound(ranges, codepoint, {}, &CodepointRange::m_last);
    return it != ranges.end() and codepoint >= it->m_first;
}

constexpr std::array<char32_t, 32> k_dec_special_graphics {{
    U'\u25C6', U'\u2592', U'\u2409', U'\u240C', U'\u240D', U'\u240A', U'\u00B0', U'\u00B1',
    U'\u2424', U'\u240B', U'\u2518', U'\u2510', U'\u250C', U'\u2514', U'\u253C', U'\u23BA',
    U'\u23BB', U'\u2500', U'\u23BC', U'\u23BD', U'\u251C', U'\u2524', U'\u2534', U'\u252C',
    U'\u2502', U'\u2264', U'\u2265', U'\u03C0', U'\u2260', U'\u00A3', U'\u00B7', U' ',
}};

} // namespace

std::optional<char32_t> Utf8StreamDecoder::push(unsigned char byte) noexcept
{
    if (m_remaining == 0u) {
        if (byte < 0x80u) { return static_cast<char32_t>(byte); }
        if ((byte & 0xE0u) == 0xC0u) { m_codepoint = byte & 0x1Fu; m_min_codepoint = 0x80u; m_remaining = 1u; return std::nullopt; }
        if ((byte & 0xF0u) == 0xE0u) { m_codepoint = byte & 0x0Fu; m_min_codepoint = 0x800u; m_remaining = 2u; return std::nullopt; }
        if ((byte & 0xF8u) == 0xF0u) { m_codepoint = byte & 0x07u; m_min_codepoint = 0x10000u; m_remaining = 3u; return std::nullopt; }
        return k_replacement_char;
    }

    if ((byte & 0xC0u) != 0x80u) {
        this->reset();
        if (byte < 0x80u) { return static_cast<char32_t>(byte); }
        return k_replacement_char;
    }

    m_codepoint = (m_codepoint << 6u) | static_cast<char32_t>(byte & 0x3Fu);
    --m_remaining;
    if (m_remaining > 0u) { return std::nullopt; }

    const char32_t out = m_codepoint;
    const char32_t min_codepoint = m_min_codepoint;
    this->reset();
    if (out < min_codepoint or out > 0x10FFFFu or (out >= 0xD800u and out <= 0xDFFFu)) { return k_replacement_char; }
    return out;
}

Utf8Encoded encode_utf8(char32_t codepoint) noexcept
{
    Utf8Encoded out {};
    if (codepoint <= 0x7Fu) {
        out.m_bytes[0] = static_cast<char>(codepoint);
        out.m_length = 1u;
        return out;
    }
    if (codepoint <= 0x7FFu) {
        out.m_bytes[0] = static_cast<char>(0xC0u | (codepoint >> 6u));
        out.m_bytes[1] = static_cast<char>(0x80u | (codepoint & 0x3Fu));
        out.m_length = 2u;
        return out;
    }
    if (codepoint <= 0xFFFFu) {
        if (codepoint >= 0xD800u and codepoint <= 0xDFFFu) { codepoint = k_replacement_char; }
        out.m_bytes[0] = static_cast<char>(0xE0u | (codepoint >> 12u));
        out.m_bytes[1] = static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu));
        out.m_bytes[2] = static_cast<char>(0x80u | (codepoint & 0x3Fu));
        out.m_length = 3u;
        return out;
    }
    if (codepoint <= 0x10FFFFu) {
        out.m_bytes[0] = static_cast<char>(0xF0u | (codepoint >> 18u));
        out.m_bytes[1] = static_cast<char>(0x80u | ((codepoint >> 12u) & 0x3Fu));
        out.m_bytes[2] = static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu));
        out.m_bytes[3] = static_cast<char>(0x80u | (codepoint & 0x3Fu));
        out.m_length = 4u;
        return out;
    }
    return encode_utf8(k_replacement_char);
}

void append_utf8(std::pmr::string & out, char32_t codepoint)
{
    const Utf8Encoded encoded = encode_utf8(codepoint);
    out.append(encoded.view());
}

int codepoint_display_width(char32_t codepoint) noexcept
{
    if (codepoint < 0x20u or (codepoint >= 0x7Fu and codepoint < 0xA0u)) { return 0; }
    if (codepoint < 0x0300u) { return 1; }
    if (in_sorted_ranges(k_zero_width_ranges, codepoint)) { return 0; }
    if (in_sorted_ranges(k_wide_ranges, codepoint)) { return 2; }
    return 1;
}

char32_t translate_dec_special_graphics(char32_t codepoint) noexcept
{
    if (codepoint < 0x60u or codepoint > 0x7Fu) { return codepoint; }
    return k_dec_special_graphics[codepoint - 0x60u];
}

} // namespace lcf::vterm::details
