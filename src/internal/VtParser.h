#pragma once

#include "internal/unicode_width.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace lcf::vterm::details {

struct CsiSequence
{
    static constexpr std::size_t k_max_params = 16u;

    std::uint16_t param(std::size_t index, std::uint16_t default_value = 0u) const noexcept
    {
        if (index >= m_param_count or m_params[index] == 0u) { return default_value; }
        return m_params[index];
    }

    std::uint16_t rawParam(std::size_t index) const noexcept
    {
        return (index < m_param_count) ? m_params[index] : static_cast<std::uint16_t>(0u);
    }

    std::span<const std::uint16_t> params() const noexcept { return std::span {m_params}.first(m_param_count); }
    bool hasColonAfter(std::size_t index) const noexcept
    { return index < k_max_params and ((m_colon_mask & (1u << index)) != 0u); }

    std::array<std::uint16_t, k_max_params> m_params {};
    std::size_t m_param_count = 0;
    std::uint16_t m_colon_mask = 0;
    char m_prefix = '\0';       // '?', '>', '<', '='
    char m_intermediate = '\0'; // ' ', '$', '!', etc.
    char m_final = '\0';
};

struct VtSink
{
    virtual ~VtSink() noexcept = default;
    virtual void onPrint(char32_t codepoint) noexcept = 0;
    virtual void onExecute(unsigned char control_byte) noexcept = 0;
    virtual void onEsc(char intermediate, char final_byte) noexcept = 0;
    virtual void onCsi(const CsiSequence & seq) noexcept = 0;
    virtual void onOsc(std::string_view payload) noexcept = 0;
};

class VtParser
{
public:
    void reset() noexcept;
    void feed(std::string_view bytes, VtSink & sink) noexcept;
private:
    enum class State : std::uint8_t
    {
        eGround = 0,
        eEscape,
        eEscapeIntermediate,
        eCsiEntry,
        eCsiParam,
        eCsiIgnore,
        eOscString,
        eOscEscape,
        eDcsIgnore,
        eDcsEscape,
    };

    void handleGround(unsigned char byte, VtSink & sink) noexcept;
    void handleEscape(unsigned char byte, VtSink & sink) noexcept;
    void handleEscapeIntermediate(unsigned char byte, VtSink & sink) noexcept;
    void handleCsiEntry(unsigned char byte, VtSink & sink) noexcept;
    void handleCsiParam(unsigned char byte, VtSink & sink) noexcept;
    void handleCsiIgnore(unsigned char byte) noexcept;
    void handleOsc(unsigned char byte, VtSink & sink) noexcept;
    void handleDcsIgnore(unsigned char byte) noexcept;
    void dispatchCsi(char final_byte, VtSink & sink) noexcept;
    void pushCsiDigit(unsigned char byte) noexcept;
    void advanceCsiParam(bool is_colon) noexcept;
    void resetCsi() noexcept;
private:
    static constexpr std::size_t k_max_osc_bytes = 512u;

    State m_state = State::eGround;
    Utf8StreamDecoder m_utf8 {};
    CsiSequence m_csi {};
    bool m_csi_has_digit = false;
    char m_esc_intermediate = '\0';
    std::array<char, k_max_osc_bytes> m_osc_buffer {};
    std::size_t m_osc_length = 0;
};

} // namespace lcf::vterm::details
