#pragma once

#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>

#include <cstdint>
#include <memory_resource>
#include <string>
#include <string_view>
#include <system_error>

namespace lcf::vterm::details {

EncodedInput encode_key_input(
    KeyEvent event, TerminalModeFlags modes, std::uint32_t kitty_keyboard_flags) noexcept;
std::error_code encode_paste_input(
    std::string_view utf8_text, TerminalModeFlags modes, std::pmr::string & out) noexcept;
EncodedInput encode_mouse_input(
    MouseEvent event, TerminalModeFlags modes, MouseTrackingMode mouse_mode) noexcept;
EncodedInput encode_focus_input(bool focused, TerminalModeFlags modes) noexcept;

} // namespace lcf::vterm::details
