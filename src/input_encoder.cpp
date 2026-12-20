#include "internal/input_encoder.h"

#include "internal/unicode_width.h"

#include <vterm/error.h>
#include <vterm/utils/enum_flags.h>

#include <algorithm>
#include <format>
#include <iterator>

namespace lcf::vterm::details {

namespace {

constexpr unsigned xterm_modifier_param(EKeyModifierFlags mods) noexcept
{
    unsigned param = 1u;
    if (utils::has_flags(mods, EKeyModifierFlags::Shift)) { param += 1u; }
    if (utils::has_flags(mods, EKeyModifierFlags::Alt)) { param += 2u; }
    if (utils::has_flags(mods, EKeyModifierFlags::Control)) { param += 4u; }
    return param;
}

EncodedInput make_literal(std::string_view text) noexcept
{
    EncodedInput out {};
    out.m_length = std::min(text.size(), out.m_bytes.size());
    std::copy_n(text.data(), out.m_length, out.m_bytes.data());
    return out;
}

template <typename... Args>
EncodedInput format_encoded(std::format_string<Args...> format, Args &&... args) noexcept
{
    EncodedInput out {};
    try {
        const auto format_result = std::format_to_n(out.m_bytes.begin(), std::ssize(out.m_bytes), format, std::forward<Args>(args)...);
        out.m_length = static_cast<std::size_t>(std::min(format_result.size, std::ssize(out.m_bytes)));
    } catch (...) {
        out.m_length = 0u;
    }
    return out;
}

EncodedInput encode_letter_key(char letter, EKeyModifierFlags mods, bool app_mode) noexcept
{
    if (mods == EKeyModifierFlags::None) {
        if (app_mode) { return format_encoded("\x1BO{}", letter); }
        return format_encoded("\x1B[{}", letter);
    }
    return format_encoded("\x1B[1;{}{}", xterm_modifier_param(mods), letter);
}

EncodedInput encode_tilde_key(unsigned code, EKeyModifierFlags mods) noexcept
{
    if (mods == EKeyModifierFlags::None) { return format_encoded("\x1B[{}~", code); }
    return format_encoded("\x1B[{};{}~", code, xterm_modifier_param(mods));
}

EncodedInput encode_f1_to_f4(char letter, EKeyModifierFlags mods) noexcept
{
    if (mods == EKeyModifierFlags::None) { return format_encoded("\x1BO{}", letter); }
    return format_encoded("\x1B[1;{}{}", xterm_modifier_param(mods), letter);
}

EncodedInput encode_ctrl_char(char32_t codepoint, EKeyModifierFlags mods, std::uint32_t kitty_flags) noexcept
{
    const bool has_shift = utils::has_flags(mods, EKeyModifierFlags::Shift);
    const bool has_alt = utils::has_flags(mods, EKeyModifierFlags::Alt);
    if (kitty_flags and (has_shift or has_alt) and codepoint >= 0x20u and codepoint <= 0x7Eu) {
        char32_t lower = codepoint;
        if (lower >= U'A' and lower <= U'Z') { lower += 32u; }
        return format_encoded("\x1B[{};{}u", static_cast<unsigned>(lower), xterm_modifier_param(mods));
    }

    char ctrl_byte = 0;
    if ((codepoint >= U'a' and codepoint <= U'z') or (codepoint >= U'A' and codepoint <= U'Z')) { ctrl_byte = static_cast<char>(codepoint & 0x1Fu); }
    else if (codepoint == U' ' or codepoint == U'@' or codepoint == U'2') { ctrl_byte = '\x00'; }
    else if (codepoint == U'[' or codepoint == U'3') { ctrl_byte = '\x1B'; }
    else if (codepoint == U'\\' or codepoint == U'4') { ctrl_byte = '\x1C'; }
    else if (codepoint == U']' or codepoint == U'5') { ctrl_byte = '\x1D'; }
    else if (codepoint == U'^' or codepoint == U'6') { ctrl_byte = '\x1E'; }
    else if (codepoint == U'_' or codepoint == U'/' or codepoint == U'7') { ctrl_byte = '\x1F'; }
    else { return {}; }

    EncodedInput out {};
    if (has_alt) { out.m_bytes[out.m_length++] = '\x1B'; }
    out.m_bytes[out.m_length++] = ctrl_byte;
    return out;
}

EncodedInput encode_character_key(char32_t codepoint, EKeyModifierFlags mods, std::uint32_t kitty_flags) noexcept
{
    if (codepoint == 0u) { return {}; }
    if (utils::has_flags(mods, EKeyModifierFlags::Control)) { return encode_ctrl_char(codepoint, mods, kitty_flags); }
    EncodedInput out {};
    if (utils::has_flags(mods, EKeyModifierFlags::Alt)) { out.m_bytes[out.m_length++] = '\x1B'; }
    const Utf8Encoded encoded = encode_utf8(codepoint);
    std::copy_n(encoded.m_bytes.data(), encoded.m_length, out.m_bytes.data() + out.m_length);
    out.m_length += encoded.m_length;
    return out;
}

EncodedInput encode_enter_key(EKeyModifierFlags mods) noexcept
{
    if (mods == EKeyModifierFlags::None) { return make_literal("\r"); }
    if (mods == EKeyModifierFlags::Alt) { return make_literal("\x1B\r"); }
    return format_encoded("\x1B[13;{}u", xterm_modifier_param(mods));
}

EncodedInput encode_tab_key(EKeyModifierFlags mods) noexcept
{
    if (mods == EKeyModifierFlags::None) { return make_literal("\t"); }
    if (mods == EKeyModifierFlags::Shift) { return make_literal("\x1B[Z"); }
    return format_encoded("\x1B[9;{}u", xterm_modifier_param(mods));
}

EncodedInput encode_backspace_key(EKeyModifierFlags mods) noexcept
{
    if (utils::has_flags(mods, EKeyModifierFlags::Control)) { return make_literal("\x08"); }
    if (utils::has_flags(mods, EKeyModifierFlags::Alt)) { return make_literal("\x1B\x7F"); }
    return make_literal("\x7F");
}

unsigned mouse_button_code(EMouseButton button) noexcept
{
    switch (button) {
        case EMouseButton::Left: { return 0u; }
        case EMouseButton::Middle: { return 1u; }
        case EMouseButton::Right: { return 2u; }
        case EMouseButton::WheelUp: { return 64u; }
        case EMouseButton::WheelDown: { return 65u; }
        case EMouseButton::None: { return 3u; }
    }
    return 3u;
}

bool mouse_event_allowed(MouseEvent event, EMouseTrackingMode mode) noexcept
{
    if (mode == EMouseTrackingMode::None) { return false; }
    if (mode == EMouseTrackingMode::X10) { return event.getKind() == EMouseEventKind::Press; }
    if (mode == EMouseTrackingMode::Normal) { return event.getKind() != EMouseEventKind::Move; }
    if (mode == EMouseTrackingMode::ButtonEvent) { return event.getKind() != EMouseEventKind::Move or event.getButton() != EMouseButton::None; }
    return true;
}

} // namespace

EncodedInput encode_key_input(KeyEvent event, ETerminalModeFlags modes, std::uint32_t kitty_keyboard_flags) noexcept
{
    const EKeyModifierFlags mods = event.getMods();
    const bool app_cursor = utils::has_flags(modes, ETerminalModeFlags::ApplicationCursorKeys);

    switch (event.getKey()) {
        case EKeyCode::Character: { return encode_character_key(event.getCodepoint(), mods, kitty_keyboard_flags); }
        case EKeyCode::Enter: { return encode_enter_key(mods); }
        case EKeyCode::Tab: { return encode_tab_key(mods); }
        case EKeyCode::Backspace: { return encode_backspace_key(mods); }
        case EKeyCode::Escape: { return make_literal("\x1B"); }
        case EKeyCode::Up: { return encode_letter_key('A', mods, app_cursor); }
        case EKeyCode::Down: { return encode_letter_key('B', mods, app_cursor); }
        case EKeyCode::Right: { return encode_letter_key('C', mods, app_cursor); }
        case EKeyCode::Left: { return encode_letter_key('D', mods, app_cursor); }
        case EKeyCode::Home: { return encode_letter_key('H', mods, app_cursor); }
        case EKeyCode::End: { return encode_letter_key('F', mods, app_cursor); }
        case EKeyCode::Insert: { return encode_tilde_key(2u, mods); }
        case EKeyCode::Delete: { return encode_tilde_key(3u, mods); }
        case EKeyCode::PageUp: { return encode_tilde_key(5u, mods); }
        case EKeyCode::PageDown: { return encode_tilde_key(6u, mods); }
        case EKeyCode::F1: { return encode_f1_to_f4('P', mods); }
        case EKeyCode::F2: { return encode_f1_to_f4('Q', mods); }
        case EKeyCode::F3: { return encode_f1_to_f4('R', mods); }
        case EKeyCode::F4: { return encode_f1_to_f4('S', mods); }
        case EKeyCode::F5: { return encode_tilde_key(15u, mods); }
        case EKeyCode::F6: { return encode_tilde_key(17u, mods); }
        case EKeyCode::F7: { return encode_tilde_key(18u, mods); }
        case EKeyCode::F8: { return encode_tilde_key(19u, mods); }
        case EKeyCode::F9: { return encode_tilde_key(20u, mods); }
        case EKeyCode::F10: { return encode_tilde_key(21u, mods); }
        case EKeyCode::F11: { return encode_tilde_key(23u, mods); }
        case EKeyCode::F12: { return encode_tilde_key(24u, mods); }
    }
    return {};
}

std::error_code encode_paste_input(std::string_view utf8_text, ETerminalModeFlags modes, std::pmr::string & out) noexcept
{
    const bool bracketed = utils::has_flags(modes, ETerminalModeFlags::BracketedPaste);
    try {
        out.clear();
        std::size_t reserve_bytes = utf8_text.size();
        if (bracketed) { reserve_bytes += 12u; }
        out.reserve(reserve_bytes);
        if (bracketed) { out.append("\x1B[200~"); }
        for (std::size_t i = 0u; i < utf8_text.size(); ++i) {
            if (bracketed and utf8_text.substr(i).starts_with("\x1B[201~")) { i += 5u; continue; }
            if (utf8_text[i] == '\r' and i + 1u < utf8_text.size() and utf8_text[i + 1u] == '\n') {
                if (bracketed) { out.push_back('\n'); }
                else { out.push_back('\r'); }
                ++i;
                continue;
            }
            if (utf8_text[i] == '\n' and not bracketed) { out.push_back('\r'); continue; }
            out.push_back(utf8_text[i]);
        }
        if (bracketed) { out.append("\x1B[201~"); }
        return {};
    } catch (...) {
        out.clear();
        return make_error_code(errc::allocation_failed);
    }
}

EncodedInput encode_mouse_input(MouseEvent event, ETerminalModeFlags modes, EMouseTrackingMode mouse_mode) noexcept
{
    if (not mouse_event_allowed(event, mouse_mode)) { return {}; }

    unsigned button_code = mouse_button_code(event.getButton());
    if (event.getKind() == EMouseEventKind::Move) { button_code += 32u; }
    if (utils::has_flags(event.getMods(), EKeyModifierFlags::Shift)) { button_code += 4u; }
    if (utils::has_flags(event.getMods(), EKeyModifierFlags::Alt)) { button_code += 8u; }
    if (utils::has_flags(event.getMods(), EKeyModifierFlags::Control)) { button_code += 16u; }

    const unsigned col = event.getPosition().getCol() + 1u;
    const unsigned row = event.getPosition().getRow() + 1u;

    if (utils::has_flags(modes, ETerminalModeFlags::SgrMouse)) {
        char suffix = 'M';
        if (event.getKind() == EMouseEventKind::Release) { suffix = 'm'; }
        return format_encoded("\x1B[<{};{};{}{}", button_code, col, row, suffix);
    }

    if (event.getKind() == EMouseEventKind::Release) { button_code |= 3u; }
    EncodedInput out = make_literal("\x1B[M");
    out.m_bytes[out.m_length++] = static_cast<char>(32u + std::min(button_code, 223u));
    out.m_bytes[out.m_length++] = static_cast<char>(32u + std::min(col, 223u));
    out.m_bytes[out.m_length++] = static_cast<char>(32u + std::min(row, 223u));
    return out;
}

EncodedInput encode_focus_input(bool focused, ETerminalModeFlags modes) noexcept
{
    if (not utils::has_flags(modes, ETerminalModeFlags::FocusReporting)) { return {}; }
    if (focused) { return make_literal("\x1B[I"); }
    return make_literal("\x1B[O");
}

} // namespace lcf::vterm::details
