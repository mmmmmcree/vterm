#pragma once

#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>
#include <vterm/utils/storage.h>

#include "internal/ScrollbackRing.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <span>
#include <system_error>
#include <vector>

namespace lcf::vterm::details {

struct SavedCursorState
{
    std::uint16_t m_row = 0;
    std::uint16_t m_col = 0;
    TextStyle m_style {};
    bool m_origin_mode = false;
    bool m_auto_wrap = true;
    bool m_pending_wrap = false;
    bool m_dec_graphics = false;
};

class ScreenGrid
{
public:
    static StorageRequirements storage_requirements(TerminalSize max_size, std::size_t max_scrollback_lines, std::size_t scrollback_cells) noexcept
    {
        const std::size_t grid_cells = static_cast<std::size_t>(max_size.getCols()) * max_size.getRows();
        return utils::details::container_overhead(4u) + utils::storage_requirements_of<Cell>(grid_cells) +
            utils::storage_requirements_of<Cell>(grid_cells) + utils::storage_requirements_of<std::uint8_t>(max_size.getRows()) +
            utils::storage_requirements_of<std::uint8_t>(max_size.getRows()) +
            ScrollbackRing::storage_requirements(max_scrollback_lines, scrollback_cells);
    }
public:
    ScreenGrid(
        std::pmr::memory_resource & resource,
        TerminalSize initial_size,
        TerminalSize max_size,
        std::size_t max_scrollback_lines,
        std::size_t scrollback_cells,
        bool reserve_max_size = true);
public:
    std::error_code resize(TerminalSize new_size) noexcept;
    void reset() noexcept;
    void clearScrollback() noexcept { m_scrollback.clear(); }
    void putCodepoint(char32_t codepoint, int width) noexcept;
    void carriageReturn() noexcept;
    void lineFeed() noexcept;
    void reverseIndex() noexcept;
    void backspace() noexcept;
    void tab() noexcept;
    void moveCursorTo(std::uint16_t row, std::uint16_t col, bool respect_origin_mode) noexcept;
    void moveCursorBy(int delta_row, int delta_col) noexcept;
    void setScrollRegion(std::uint16_t top, std::uint16_t bottom) noexcept;
    void saveCursor() noexcept;
    void restoreCursor() noexcept;
    void eraseDisplay(unsigned mode) noexcept;
    void eraseLine(unsigned mode) noexcept;
    void eraseChars(std::uint16_t count) noexcept;
    void insertLines(std::uint16_t count) noexcept;
    void deleteLines(std::uint16_t count) noexcept;
    void insertChars(std::uint16_t count) noexcept;
    void deleteChars(std::uint16_t count) noexcept;
    void scrollUp(std::uint16_t count) noexcept;
    void scrollDown(std::uint16_t count) noexcept;
    bool enterAlternateScreen(bool save_cursor_first) noexcept;
    void leaveAlternateScreen(bool restore_cursor_after) noexcept;
    TextStyle & activeStyle() noexcept { return m_style; }
    void setAutoWrap(bool enabled) noexcept { m_auto_wrap = enabled; if (not enabled) { m_pending_wrap = false; } }
    void setOriginMode(bool enabled) noexcept;
    void setCursorVisible(bool visible) noexcept { m_cursor_visible = visible; }
    void setCursorStyle(CursorShape shape, bool blinking) noexcept { m_cursor_shape = shape; m_cursor_blinking = blinking; }
    void setDecGraphics(bool enabled) noexcept { m_dec_graphics = enabled; }
public:
    TerminalSize getSize() const noexcept { return m_size; }
    TerminalSize getMaxSize() const noexcept { return m_max_size; }
    CursorState getCursor() const noexcept
    {
        return CursorState {
            .m_position = {.m_row = m_cursor_row, .m_col = m_cursor_col},
            .m_shape = m_cursor_shape,
            .m_visible = m_cursor_visible,
            .m_blinking = m_cursor_blinking,
        };
    }
    bool isAlternateScreen() const noexcept { return m_active_screen == k_alt_screen; }
    bool isAutoWrap() const noexcept { return m_auto_wrap; }
    bool isOriginMode() const noexcept { return m_origin_mode; }
    bool isCursorVisible() const noexcept { return m_cursor_visible; }
    bool isDecGraphics() const noexcept { return m_dec_graphics; }
    std::size_t getScrollbackCount() const noexcept
    {
        if (m_active_screen == k_alt_screen) { return 0u; }
        return m_scrollback.size();
    }
    void copyViewport(
        std::size_t requested_scroll_offset,
        std::pmr::vector<Cell> & cells_out,
        std::pmr::vector<std::uint8_t> & wrapped_out,
        std::size_t & actual_scroll_offset_out) const;
private:
    static constexpr std::size_t k_primary_screen = 0u;
    static constexpr std::size_t k_alt_screen = 1u;
    Cell blankCell() const noexcept;
    std::span<Cell> activeCells() noexcept { return m_cells[m_active_screen]; }
    std::span<const Cell> activeCells() const noexcept { return m_cells[m_active_screen]; }
    std::span<std::uint8_t> activeWrapped() noexcept { return m_wrapped[m_active_screen]; }
    std::span<const std::uint8_t> activeWrapped() const noexcept { return m_wrapped[m_active_screen]; }
    std::span<Cell> rowSpan(std::uint16_t row) noexcept;
    std::span<const Cell> rowSpan(std::uint16_t row) const noexcept;
    void clearWideOverlap(std::uint16_t row, std::uint16_t col) noexcept;
    void clearRows(std::uint16_t first_row, std::uint16_t last_row_inclusive) noexcept;
    void scrollRegionUp(std::uint16_t top, std::uint16_t bottom, std::uint16_t count, bool push_scrollback) noexcept;
    void scrollRegionDown(std::uint16_t top, std::uint16_t bottom, std::uint16_t count) noexcept;
    std::uint16_t pushOverflowToScrollback(std::uint16_t new_rows) noexcept;
    std::uint16_t pullRowsFromScrollback(std::uint16_t old_rows, std::uint16_t new_rows) noexcept;
    void resizeBuffer(std::pmr::vector<Cell> & cells, std::pmr::vector<std::uint8_t> & wrapped, TerminalSize old_size, TerminalSize new_size) noexcept;
private:
    TerminalSize m_size {};
    TerminalSize m_max_size {};
    std::array<std::pmr::vector<Cell>, 2> m_cells;
    std::array<std::pmr::vector<std::uint8_t>, 2> m_wrapped;
    ScrollbackRing m_scrollback;
    TextStyle m_style {};
    std::array<SavedCursorState, 2> m_saved_cursor {};
    std::uint16_t m_cursor_row = 0;
    std::uint16_t m_cursor_col = 0;
    std::uint16_t m_scroll_top = 0;
    std::uint16_t m_scroll_bottom = 0;
    std::size_t m_active_screen = k_primary_screen;
    CursorShape m_cursor_shape = CursorShape::eBlock;
    bool m_cursor_visible = true;
    bool m_cursor_blinking = true;
    bool m_auto_wrap = true;
    bool m_origin_mode = false;
    bool m_pending_wrap = false;
    bool m_dec_graphics = false;
    bool m_reserve_max_size = true;
};

} // namespace lcf::vterm::details
