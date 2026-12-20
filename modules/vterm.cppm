module;

#include <vterm/VirtualTerminal.h>
#include <vterm/error.h>
#include <vterm/utils/color.h>
#include <vterm/utils/handle.h>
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
using lcf::vterm::config::k_default_working_directory_max_bytes;
using lcf::vterm::config::k_default_foreground;
using lcf::vterm::config::k_default_background;
} // namespace config

// Error handling
using lcf::vterm::errc;
using lcf::vterm::error_category;
using lcf::vterm::make_error_code;

// Public enum flag ADL operators
using lcf::vterm::vterm_enum_flags_c;
using lcf::vterm::operator|;
using lcf::vterm::operator&;
using lcf::vterm::operator^;
using lcf::vterm::operator~;
using lcf::vterm::operator|=;
using lcf::vterm::operator&=;
using lcf::vterm::operator^=;

// Enumerations
using lcf::vterm::EReadStatus;
using lcf::vterm::EColorKind;
using lcf::vterm::IndexedColor;
using lcf::vterm::ETextStyleFlags;
using lcf::vterm::ECellWidthKind;
using lcf::vterm::ECursorShape;
using lcf::vterm::EMouseTrackingMode;
using lcf::vterm::EWakeTargetKind;
using lcf::vterm::ETerminalModeFlags;
using lcf::vterm::EKeyCode;
using lcf::vterm::EKeyModifierFlags;
using lcf::vterm::EMouseButton;
using lcf::vterm::EMouseEventKind;

// Value structs
using lcf::vterm::Rgb;
using lcf::vterm::Color;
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

// Concepts
using lcf::vterm::wakeable_c;

// Utilities
namespace utils {
using lcf::vterm::utils::is_enum_flags_v;
using lcf::vterm::utils::enum_flags_c;
using lcf::vterm::utils::bit_or;
using lcf::vterm::utils::bit_and;
using lcf::vterm::utils::bit_xor;
using lcf::vterm::utils::bit_not;
using lcf::vterm::utils::has_flags;
using lcf::vterm::utils::has_any_flags;

namespace operators {
using lcf::vterm::utils::operators::operator|;
using lcf::vterm::utils::operators::operator&;
using lcf::vterm::utils::operators::operator^;
using lcf::vterm::utils::operators::operator~;
using lcf::vterm::utils::operators::operator|=;
using lcf::vterm::utils::operators::operator&=;
using lcf::vterm::utils::operators::operator^=;
} // namespace operators

using lcf::vterm::utils::storage_requirements_of;

using lcf::vterm::utils::adopt_handle_t;
using lcf::vterm::utils::retain_handle_t;
using lcf::vterm::utils::adopt_handle;
using lcf::vterm::utils::retain_handle;
using lcf::vterm::utils::handle_c;
using lcf::vterm::utils::handle_traits;
using lcf::vterm::utils::handle_traits_c;
using lcf::vterm::utils::unique_handle_traits;
using lcf::vterm::utils::unique_handle_traits_c;
using lcf::vterm::utils::shared_handle_traits;
using lcf::vterm::utils::shared_handle_traits_c;
using lcf::vterm::utils::BorrowedHandle;
using lcf::vterm::utils::UniqueHandle;
using lcf::vterm::utils::SharedHandle;
using lcf::vterm::utils::is_borrowed_handle_v;
using lcf::vterm::utils::is_unique_handle_v;
using lcf::vterm::utils::is_shared_handle_v;
using lcf::vterm::utils::handle_wrapper_c;
using lcf::vterm::utils::owning_handle_wrapper_c;
using lcf::vterm::utils::operator==;
using lcf::vterm::utils::operator<=>;
using lcf::vterm::utils::OutHandleProxy;
using lcf::vterm::utils::adopt_out_t;
using lcf::vterm::utils::adopt_out;

using lcf::vterm::utils::AnyWakeableRef;
using lcf::vterm::utils::xterm_color_to_rgb;
using lcf::vterm::utils::to_rgb;
using lcf::vterm::utils::resolve_rgb;
} // namespace utils

// Options & primary types
using lcf::vterm::VirtualTerminalOptions;
using lcf::vterm::ScreenBuffer;
using lcf::vterm::VirtualTerminal;
using lcf::vterm::make_virtual_terminal;

} // namespace lcf::vterm
