#pragma once

#include <vterm/config/macros.h>
#include <vterm/declarations/structs.h>

#include <cstddef>
#include <cstdint>

LCF_VTERM_EXPORT
namespace lcf::vterm::config {

inline constexpr std::uint16_t k_default_cols = 80u;
inline constexpr std::uint16_t k_default_rows = 24u;
inline constexpr std::uint16_t k_default_max_cols = 256u;
inline constexpr std::uint16_t k_default_max_rows = 128u;
inline constexpr std::size_t k_default_max_scrollback_lines = 2000u;
inline constexpr std::size_t k_default_scrollback_cell_capacity = 128u * 1024u;
inline constexpr std::size_t k_default_reply_buffer_bytes = 4096u;
inline constexpr std::size_t k_default_title_max_bytes = 256u;
inline constexpr std::size_t k_default_working_directory_max_bytes = 1024u;
inline constexpr Rgb k_default_foreground {224u, 228u, 234u};
inline constexpr Rgb k_default_background {18u, 22u, 30u};

} // namespace lcf::vterm::config
