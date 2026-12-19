#include "internal/VtParser.h"

#include <algorithm>
#include <limits>

namespace lcf::vterm::details {

namespace {

constexpr unsigned k_csi_param_max = std::numeric_limits<std::uint16_t>::max();

bool is_c0_control(unsigned char byte) noexcept { return byte < 0x20u; }
bool is_csi_final(unsigned char byte) noexcept { return byte >= 0x40u and byte <= 0x7Eu; }
bool is_intermediate(unsigned char byte) noexcept { return byte >= 0x20u and byte <= 0x2Fu; }
bool is_csi_prefix(unsigned char byte) noexcept { return byte >= 0x3Cu and byte <= 0x3Fu; }

} // namespace

void VtParser::reset() noexcept
{
    m_state = State::eGround;
    m_utf8.reset();
    this->resetCsi();
    m_esc_intermediate = '\0';
    m_osc_length = 0u;
}

void VtParser::feed(std::string_view bytes, VtSink & sink) noexcept
{
    for (const char ch : bytes) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte == 0x18u or byte == 0x1Au) {
            m_utf8.reset();
            m_state = State::eGround;
            continue;
        }
        if (byte == 0x1Bu and m_state != State::eOscString and m_state != State::eDcsIgnore) {
            m_utf8.reset();
            m_esc_intermediate = '\0';
            m_state = State::eEscape;
            continue;
        }

        switch (m_state) {
            case State::eGround: { this->handleGround(byte, sink); } break;
            case State::eEscape: { this->handleEscape(byte, sink); } break;
            case State::eEscapeIntermediate: { this->handleEscapeIntermediate(byte, sink); } break;
            case State::eCsiEntry: { this->handleCsiEntry(byte, sink); } break;
            case State::eCsiParam: { this->handleCsiParam(byte, sink); } break;
            case State::eCsiIgnore: { this->handleCsiIgnore(byte); } break;
            case State::eOscString: { this->handleOsc(byte, sink); } break;
            case State::eOscEscape: {
                if (byte == '\\') {
                    sink.onOsc(std::string_view {m_osc_buffer.data(), m_osc_length});
                    m_osc_length = 0u;
                    m_state = State::eGround;
                } else {
                    m_state = State::eOscString;
                }
            } break;
            case State::eDcsIgnore: { this->handleDcsIgnore(byte); } break;
            case State::eDcsEscape: {
                if (byte == '\\') { m_state = State::eGround; }
                else { m_state = State::eDcsIgnore; }
            } break;
        }
    }
}

void VtParser::handleGround(unsigned char byte, VtSink & sink) noexcept
{
    if (is_c0_control(byte)) {
        m_utf8.reset();
        sink.onExecute(byte);
        return;
    }
    if (byte == 0x7Fu) { return; }
    if (const auto codepoint = m_utf8.push(byte)) { sink.onPrint(*codepoint); }
}

void VtParser::handleEscape(unsigned char byte, VtSink & sink) noexcept
{
    if (is_c0_control(byte)) { sink.onExecute(byte); return; }
    if (byte == '[') { this->resetCsi(); m_state = State::eCsiEntry; return; }
    if (byte == ']') { m_osc_length = 0u; m_state = State::eOscString; return; }
    if (byte == 'P' or byte == '_' or byte == '^' or byte == 'X') { m_state = State::eDcsIgnore; return; }
    if (is_intermediate(byte)) {
        m_esc_intermediate = static_cast<char>(byte);
        m_state = State::eEscapeIntermediate;
        return;
    }
    if (byte >= 0x30u and byte <= 0x7Eu) { sink.onEsc('\0', static_cast<char>(byte)); }
    m_state = State::eGround;
}

void VtParser::handleEscapeIntermediate(unsigned char byte, VtSink & sink) noexcept
{
    if (is_c0_control(byte)) { sink.onExecute(byte); return; }
    if (is_intermediate(byte)) { return; }
    if (byte >= 0x30u and byte <= 0x7Eu) { sink.onEsc(m_esc_intermediate, static_cast<char>(byte)); }
    m_state = State::eGround;
}

void VtParser::handleCsiEntry(unsigned char byte, VtSink & sink) noexcept
{
    if (is_c0_control(byte)) { sink.onExecute(byte); return; }
    if (is_csi_prefix(byte)) {
        m_csi.m_prefix = static_cast<char>(byte);
        m_state = State::eCsiParam;
        return;
    }
    if (byte >= '0' and byte <= '9') {
        this->pushCsiDigit(byte);
        m_state = State::eCsiParam;
        return;
    }
    if (byte == ';' or byte == ':') {
        this->advanceCsiParam(byte == ':');
        m_state = State::eCsiParam;
        return;
    }
    if (is_intermediate(byte)) {
        m_csi.m_intermediate = static_cast<char>(byte);
        m_state = State::eCsiParam;
        return;
    }
    if (is_csi_final(byte)) {
        this->dispatchCsi(static_cast<char>(byte), sink);
        return;
    }
    m_state = State::eCsiIgnore;
}

void VtParser::handleCsiParam(unsigned char byte, VtSink & sink) noexcept
{
    if (is_c0_control(byte)) { sink.onExecute(byte); return; }
    if (byte >= '0' and byte <= '9') { this->pushCsiDigit(byte); return; }
    if (byte == ';' or byte == ':') { this->advanceCsiParam(byte == ':'); return; }
    if (is_intermediate(byte)) { m_csi.m_intermediate = static_cast<char>(byte); return; }
    if (is_csi_final(byte)) { this->dispatchCsi(static_cast<char>(byte), sink); return; }
    m_state = State::eCsiIgnore;
}

void VtParser::handleCsiIgnore(unsigned char byte) noexcept
{
    if (is_csi_final(byte)) { m_state = State::eGround; }
}

void VtParser::handleOsc(unsigned char byte, VtSink & sink) noexcept
{
    if (byte == 0x07u) {
        sink.onOsc(std::string_view {m_osc_buffer.data(), m_osc_length});
        m_osc_length = 0u;
        m_state = State::eGround;
        return;
    }
    if (byte == 0x1Bu) { m_state = State::eOscEscape; return; }
    if (m_osc_length < m_osc_buffer.size()) { m_osc_buffer[m_osc_length++] = static_cast<char>(byte); }
}

void VtParser::handleDcsIgnore(unsigned char byte) noexcept
{
    if (byte == 0x1Bu) { m_state = State::eDcsEscape; }
}

void VtParser::dispatchCsi(char final_byte, VtSink & sink) noexcept
{
    if (m_csi_has_digit and m_csi.m_param_count < CsiSequence::k_max_params) { ++m_csi.m_param_count; }
    m_csi.m_final = final_byte;
    sink.onCsi(m_csi);
    m_state = State::eGround;
}

void VtParser::pushCsiDigit(unsigned char byte) noexcept
{
    if (m_csi.m_param_count >= CsiSequence::k_max_params) { return; }
    auto & value = m_csi.m_params[m_csi.m_param_count];
    const unsigned digit = static_cast<unsigned>(byte - '0');
    value = static_cast<std::uint16_t>(std::min<unsigned>(k_csi_param_max, value * 10u + digit));
    m_csi_has_digit = true;
}

void VtParser::advanceCsiParam(bool is_colon) noexcept
{
    if (is_colon and m_csi.m_param_count < CsiSequence::k_max_params) {
        m_csi.m_colon_mask = static_cast<std::uint16_t>(m_csi.m_colon_mask | (1u << m_csi.m_param_count));
    }
    if (m_csi.m_param_count < CsiSequence::k_max_params) { ++m_csi.m_param_count; }
    m_csi_has_digit = true;
}

void VtParser::resetCsi() noexcept
{
    m_csi = {};
    m_csi_has_digit = false;
}

} // namespace lcf::vterm::details
