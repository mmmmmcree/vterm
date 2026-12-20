#pragma once

#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>

#include <cstdint>
#include <memory_resource>
#include <string>
#include <string_view>
#include <system_error>

namespace lcf::vterm::details {

EncodedInput encode_key_input(KeyEvent event, ETerminalModeFlags modes, std::uint32_t kitty_keyboard_flags) noexcept;
std::error_code encode_paste_input(std::string_view utf8_text, ETerminalModeFlags modes, std::pmr::string & out) noexcept;
EncodedInput encode_mouse_input(MouseEvent event, ETerminalModeFlags modes, EMouseTrackingMode mouse_mode) noexcept;
EncodedInput encode_focus_input(bool focused, ETerminalModeFlags modes) noexcept;

} // namespace lcf::vterm::details
