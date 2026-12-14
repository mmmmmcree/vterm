module;

#include <vterm/VirtualTerminal.h>
#include <vterm/error.h>
#include <vterm/utils/color.h>
#include <vterm/utils/storage.h>

export module lcf.vterm;

export namespace lcf::vterm {

namespace config {
using lcf::vterm::config::k_default_cols;
using lcf::vterm::config::k_default_rows;
using lcf::vterm::config::k_default_max_cols;
using lcf::vterm::config::k_default_max_rows;
using lcf::vterm::config::k_default_max_scrollback_lines;
using lcf::vterm::config::k_default_scrollback_cell_capacity;
using lcf::vterm::config::k_default_reply_buffer_bytes;
using lcf::vterm::config::k_default_title_max_bytes;
using lcf::vterm::config::k_default_foreground;
using lcf::vterm::config::k_default_background;
} // namespace config

using lcf::vterm::is_enum_flags_v;
using lcf::vterm::enum_flags_c;
using lcf::vterm::operator|;
using lcf::vterm::operator&;
using lcf::vterm::operator^;
using lcf::vterm::operator~;
using lcf::vterm::operator|=;
using lcf::vterm::operator&=;
using lcf::vterm::operator^=;
using lcf::vterm::has_flags;
using lcf::vterm::has_any_flags;

using lcf::vterm::wakeable_c;
using lcf::vterm::AnyWakeableRef;
using lcf::vterm::unique_handle_traits_c;
using lcf::vterm::UniqueHandle;

using lcf::vterm::errc;
using lcf::vterm::vterm_category;
using lcf::vterm::make_error_code;

using lcf::vterm::ColorKind;
using lcf::vterm::IndexedColor;
using lcf::vterm::TextStyleFlags;
using lcf::vterm::CellFlags;
using lcf::vterm::CursorShape;
using lcf::vterm::MouseTrackingMode;
using lcf::vterm::WakeTargetKind;
using lcf::vterm::TerminalModeFlags;
using lcf::vterm::KeyCode;
using lcf::vterm::KeyModFlags;
using lcf::vterm::MouseButton;
using lcf::vterm::MouseEventKind;

using lcf::vterm::Rgb;
using lcf::vterm::Color;
using lcf::vterm::xterm_color_to_rgb;
using lcf::vterm::to_rgb;
using lcf::vterm::resolve_rgb;
using lcf::vterm::TextStyle;
using lcf::vterm::TerminalSize;
using lcf::vterm::GridPosition;
using lcf::vterm::Cell;
using lcf::vterm::CursorState;
using lcf::vterm::KeyEvent;
using lcf::vterm::MouseEvent;
using lcf::vterm::EncodedInput;
using lcf::vterm::ScreenBufferCapacity;
using lcf::vterm::TerminalSnapshot;
using lcf::vterm::StorageRequirements;
using lcf::vterm::storage_requirements_of;
using lcf::vterm::operator+;

using lcf::vterm::VirtualTerminalOptions;
using lcf::vterm::ScreenBuffer;
using lcf::vterm::VirtualTerminal;
using lcf::vterm::make_virtual_terminal;

} // namespace lcf::vterm
