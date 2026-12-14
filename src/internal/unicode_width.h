#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <optional>
#include <string>
#include <string_view>

namespace lcf::vterm::details {

struct Utf8Encoded
{
    std::string_view view() const noexcept { return {m_bytes.data(), m_length}; }
    bool isEmpty() const noexcept { return m_length == 0u; }

    std::array<char, 4> m_bytes {};
    std::size_t m_length = 0;
};

class Utf8StreamDecoder
{
public:
    void reset() noexcept { m_codepoint = 0u; m_remaining = 0u; m_min_codepoint = 0u; }
    std::optional<char32_t> push(unsigned char byte) noexcept;
private:
    char32_t m_codepoint = 0;
    char32_t m_min_codepoint = 0;
    std::uint8_t m_remaining = 0;
};

Utf8Encoded encode_utf8(char32_t codepoint) noexcept;
void append_utf8(std::pmr::string & out, char32_t codepoint);
int codepoint_display_width(char32_t codepoint) noexcept;
char32_t translate_dec_special_graphics(char32_t codepoint) noexcept;

} // namespace lcf::vterm::details
