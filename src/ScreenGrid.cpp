#include "internal/ScreenGrid.h"

#include <vterm/error.h>

#include <algorithm>
#include <ranges>

namespace lcf::vterm::details {

namespace stdr = std::ranges;

namespace {

constexpr std::uint16_t k_tab_stop_width = 8u;

} // namespace

ScreenGrid::ScreenGrid(
    std::pmr::memory_resource & resource,
    TerminalSize initial_size,
    TerminalSize max_size,
    std::size_t max_scrollback_lines,
    std::size_t scrollback_cells,
    bool reserve_max_size) :
    m_size(initial_size),
    m_max_size(max_size),
    m_cells {{std::pmr::vector<Cell>(std::addressof(resource)), std::pmr::vector<Cell>(std::addressof(resource))}},
    m_row_wrapped {{std::pmr::vector<std::uint8_t>(std::addressof(resource)), std::pmr::vector<std::uint8_t>(std::addressof(resource))}},
    m_scrollback(resource, max_scrollback_lines, scrollback_cells),
    m_reserve_max_size(reserve_max_size)
{
    const std::size_t cur_cells = static_cast<std::size_t>(initial_size.getCols()) * initial_size.getRows();
    if (m_reserve_max_size) {
        const std::size_t max_cells = static_cast<std::size_t>(max_size.getCols()) * max_size.getRows();
        m_cells[k_primary_screen].reserve(max_cells);
        m_row_wrapped[k_primary_screen].reserve(max_size.getRows());
    }
    m_cells[k_primary_screen].assign(cur_cells, Cell {});
    m_row_wrapped[k_primary_screen].assign(initial_size.getRows(), 0u);
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(initial_size.getRows() - 1u);
}

std::error_code ScreenGrid::resize(TerminalSize new_size) noexcept
{
    if (new_size.isEmpty()) { return make_error_code(errc::invalid_argument); }
    if (new_size == m_size) { return {}; }

    std::size_t screen_count = 1u;
    if (m_active_screen == k_alt_screen) { screen_count = m_cells.size(); }

    const std::size_t needed_cells = static_cast<std::size_t>(new_size.getCols()) * new_size.getRows();
    try {
        for (std::size_t screen_index = 0u; screen_index < screen_count; ++screen_index) {
            if (needed_cells > m_cells[screen_index].capacity()) { m_cells[screen_index].reserve(needed_cells); }
            if (new_size.getRows() > m_row_wrapped[screen_index].capacity()) { m_row_wrapped[screen_index].reserve(new_size.getRows()); }
        }
    } catch (...) {
        return make_error_code(errc::allocation_failed);
    }

    const TerminalSize old_size = m_size;
    std::uint16_t pushed = 0u;
    if (m_active_screen == k_primary_screen and new_size.getRows() < old_size.getRows()) {
        pushed = this->pushOverflowToScrollback(new_size.getRows());
    }

    for (std::size_t screen_index = 0u; screen_index < screen_count; ++screen_index) {
        this->resizeBuffer(m_cells[screen_index], m_row_wrapped[screen_index], old_size, new_size);
    }

    m_size = new_size;
    m_max_size = {std::max(m_max_size.getCols(), new_size.getCols()), std::max(m_max_size.getRows(), new_size.getRows())};
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(new_size.getRows() - 1u);

    std::uint16_t pulled = 0u;
    if (m_active_screen == k_primary_screen and new_size.getRows() > old_size.getRows()) {
        pulled = this->pullRowsFromScrollback(old_size.getRows(), new_size.getRows());
    }

    if (pushed > 0u) {
        m_cursor_row = static_cast<std::uint16_t>(m_cursor_row - std::min(m_cursor_row, pushed));
        m_saved_cursor[k_primary_screen].m_row = static_cast<std::uint16_t>(
            m_saved_cursor[k_primary_screen].m_row - std::min(m_saved_cursor[k_primary_screen].m_row, pushed));
    }
    if (pulled > 0u) {
        m_cursor_row = static_cast<std::uint16_t>(std::min<std::uint32_t>(static_cast<std::uint32_t>(m_cursor_row) + pulled, m_scroll_bottom));
        m_saved_cursor[k_primary_screen].m_row = static_cast<std::uint16_t>(
            std::min<std::uint32_t>(static_cast<std::uint32_t>(m_saved_cursor[k_primary_screen].m_row) + pulled, m_scroll_bottom));
    }
    m_cursor_row = std::min<std::uint16_t>(m_cursor_row, m_scroll_bottom);
    m_cursor_col = std::min<std::uint16_t>(m_cursor_col, static_cast<std::uint16_t>(new_size.getCols() - 1u));
    m_pending_wrap = false;
    return {};
}

void ScreenGrid::reset() noexcept
{
    m_active_screen = k_primary_screen;
    m_style = {};
    m_cursor_row = 0u;
    m_cursor_col = 0u;
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    m_cursor_shape = ECursorShape::Block;
    m_cursor_visible = true;
    m_cursor_blinking = true;
    m_auto_wrap = true;
    m_origin_mode = false;
    m_pending_wrap = false;
    m_dec_graphics = false;
    m_saved_cursor = {};
    for (std::size_t screen_index = 0u; screen_index < m_cells.size(); ++screen_index) {
        stdr::fill(m_cells[screen_index], Cell {});
        stdr::fill(m_row_wrapped[screen_index], static_cast<std::uint8_t>(0u));
    }
    m_scrollback.clear();
}

void ScreenGrid::putCodepoint(char32_t codepoint, int width) noexcept
{
    const std::uint16_t cols = m_size.getCols();
    const bool wide = (width >= 2 and cols >= 2u);

    if (m_pending_wrap) {
        this->activeWrapped()[m_cursor_row] = 1u;
        m_cursor_col = 0u;
        m_pending_wrap = false;
        this->lineFeed();
    }

    if (wide and m_cursor_col + 1u >= cols) {
        if (m_auto_wrap) {
            this->clearWideOverlap(m_cursor_row, m_cursor_col);
            this->rowSpan(m_cursor_row)[m_cursor_col] = this->blankCell();
            this->activeWrapped()[m_cursor_row] = 1u;
            m_cursor_col = 0u;
            this->lineFeed();
        } else {
            m_cursor_col = static_cast<std::uint16_t>(cols - 2u);
        }
    }

    this->clearWideOverlap(m_cursor_row, m_cursor_col);
    std::span<Cell> row = this->rowSpan(m_cursor_row);
    if (wide) {
        this->clearWideOverlap(m_cursor_row, static_cast<std::uint16_t>(m_cursor_col + 1u));
        row[m_cursor_col] = Cell {codepoint, m_style, ECellWidthKind::WideLead};
        row[m_cursor_col + 1u] = Cell {U' ', m_style, ECellWidthKind::WideTrail};
        if (m_cursor_col + 2u >= cols) {
            m_cursor_col = static_cast<std::uint16_t>(cols - 1u);
            m_pending_wrap = m_auto_wrap;
        } else {
            m_cursor_col = static_cast<std::uint16_t>(m_cursor_col + 2u);
        }
        return;
    }

    row[m_cursor_col] = Cell {codepoint, m_style, ECellWidthKind::Normal};
    if (m_cursor_col + 1u >= cols) {
        m_pending_wrap = m_auto_wrap;
    } else {
        ++m_cursor_col;
    }
}

void ScreenGrid::carriageReturn() noexcept
{
    m_cursor_col = 0u;
    m_pending_wrap = false;
}

void ScreenGrid::lineFeed() noexcept
{
    m_pending_wrap = false;
    if (m_cursor_row == m_scroll_bottom) {
        const bool push_scrollback = (m_active_screen == k_primary_screen and m_scroll_top == 0u);
        this->scrollRegionUp(m_scroll_top, m_scroll_bottom, 1u, push_scrollback);
        return;
    }
    if (m_cursor_row + 1u < m_size.getRows()) { ++m_cursor_row; }
}

void ScreenGrid::reverseIndex() noexcept
{
    m_pending_wrap = false;
    if (m_cursor_row == m_scroll_top) {
        this->scrollRegionDown(m_scroll_top, m_scroll_bottom, 1u);
        return;
    }
    if (m_cursor_row > 0u) { --m_cursor_row; }
}

void ScreenGrid::backspace() noexcept
{
    m_pending_wrap = false;
    if (m_cursor_col > 0u) { --m_cursor_col; }
}

void ScreenGrid::tab() noexcept
{
    m_pending_wrap = false;
    const std::uint16_t next_stop = static_cast<std::uint16_t>(((m_cursor_col / k_tab_stop_width) + 1u) * k_tab_stop_width);
    m_cursor_col = std::min<std::uint16_t>(next_stop, static_cast<std::uint16_t>(m_size.getCols() - 1u));
}

void ScreenGrid::moveCursorTo(std::uint16_t row, std::uint16_t col, bool respect_origin_mode) noexcept
{
    m_pending_wrap = false;
    std::uint16_t min_row = 0u;
    std::uint16_t max_row = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    if (respect_origin_mode and m_origin_mode) {
        min_row = m_scroll_top;
        max_row = m_scroll_bottom;
    }
    const std::uint32_t target_row = static_cast<std::uint32_t>(min_row) + row;
    m_cursor_row = static_cast<std::uint16_t>(std::min<std::uint32_t>(target_row, max_row));
    m_cursor_col = std::min<std::uint16_t>(col, static_cast<std::uint16_t>(m_size.getCols() - 1u));
}

void ScreenGrid::moveCursorBy(int delta_row, int delta_col) noexcept
{
    m_pending_wrap = false;
    int min_row = 0;
    int max_row = static_cast<int>(m_size.getRows() - 1u);
    if (m_origin_mode) {
        min_row = m_scroll_top;
        max_row = m_scroll_bottom;
    }
    const int max_col = static_cast<int>(m_size.getCols() - 1u);
    m_cursor_row = static_cast<std::uint16_t>(std::clamp(static_cast<int>(m_cursor_row) + delta_row, min_row, max_row));
    m_cursor_col = static_cast<std::uint16_t>(std::clamp(static_cast<int>(m_cursor_col) + delta_col, 0, max_col));
}

void ScreenGrid::setScrollRegion(std::uint16_t top, std::uint16_t bottom) noexcept
{
    const std::uint16_t last_row = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    const std::uint16_t clamped_top = std::min(top, last_row);
    const std::uint16_t clamped_bottom = std::min(bottom, last_row);
    if (clamped_top >= clamped_bottom) { return; }
    m_scroll_top = clamped_top;
    m_scroll_bottom = clamped_bottom;
    this->moveCursorTo(0u, 0u, true);
}

void ScreenGrid::saveCursor() noexcept
{
    m_saved_cursor[m_active_screen] = SavedCursorState {
        .m_row = m_cursor_row,
        .m_col = m_cursor_col,
        .m_style = m_style,
        .m_origin_mode = m_origin_mode,
        .m_auto_wrap = m_auto_wrap,
        .m_pending_wrap = m_pending_wrap,
        .m_dec_graphics = m_dec_graphics,
    };
}

void ScreenGrid::restoreCursor() noexcept
{
    const SavedCursorState & slot = m_saved_cursor[m_active_screen];
    m_cursor_row = std::min<std::uint16_t>(slot.m_row, static_cast<std::uint16_t>(m_size.getRows() - 1u));
    m_cursor_col = std::min<std::uint16_t>(slot.m_col, static_cast<std::uint16_t>(m_size.getCols() - 1u));
    m_style = slot.m_style;
    m_origin_mode = slot.m_origin_mode;
    m_auto_wrap = slot.m_auto_wrap;
    m_pending_wrap = slot.m_pending_wrap;
    m_dec_graphics = slot.m_dec_graphics;
}

void ScreenGrid::eraseDisplay(unsigned mode) noexcept
{
    m_pending_wrap = false;
    const std::uint16_t last_row = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    if (mode == 0u) {
        this->eraseLine(0u);
        if (m_cursor_row < last_row) { this->clearRows(static_cast<std::uint16_t>(m_cursor_row + 1u), last_row); }
        return;
    }
    if (mode == 1u) {
        if (m_cursor_row > 0u) { this->clearRows(0u, static_cast<std::uint16_t>(m_cursor_row - 1u)); }
        this->eraseLine(1u);
        return;
    }
    if (mode == 2u) {
        this->clearRows(0u, last_row);
        return;
    }
    if (mode == 3u) {
        this->clearRows(0u, last_row);
        if (m_active_screen == k_primary_screen) { m_scrollback.clear(); }
    }
}

void ScreenGrid::eraseLine(unsigned mode) noexcept
{
    m_pending_wrap = false;
    std::span<Cell> row = this->rowSpan(m_cursor_row);
    const Cell blank = this->blankCell();
    if (mode == 0u) {
        this->clearWideOverlap(m_cursor_row, m_cursor_col);
        stdr::fill(row.subspan(m_cursor_col), blank);
        this->activeWrapped()[m_cursor_row] = 0u;
        return;
    }
    if (mode == 1u) {
        this->clearWideOverlap(m_cursor_row, m_cursor_col);
        stdr::fill(row.first(static_cast<std::size_t>(m_cursor_col) + 1u), blank);
        return;
    }
    if (mode == 2u) {
        stdr::fill(row, blank);
        this->activeWrapped()[m_cursor_row] = 0u;
    }
}

void ScreenGrid::eraseChars(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    std::span<Cell> row = this->rowSpan(m_cursor_row);
    const std::uint16_t end = static_cast<std::uint16_t>(std::min<std::size_t>(row.size(), static_cast<std::size_t>(m_cursor_col) + count));
    this->clearWideOverlap(m_cursor_row, m_cursor_col);
    this->clearWideOverlap(m_cursor_row, static_cast<std::uint16_t>(end - 1u));
    stdr::fill(row.subspan(m_cursor_col, end - m_cursor_col), this->blankCell());
}

void ScreenGrid::insertLines(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    if (m_cursor_row < m_scroll_top or m_cursor_row > m_scroll_bottom) { return; }
    this->scrollRegionDown(m_cursor_row, m_scroll_bottom, count);
}

void ScreenGrid::deleteLines(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    if (m_cursor_row < m_scroll_top or m_cursor_row > m_scroll_bottom) { return; }
    this->scrollRegionUp(m_cursor_row, m_scroll_bottom, count, false);
}

void ScreenGrid::insertChars(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    std::span<Cell> row = this->rowSpan(m_cursor_row);
    const std::size_t cols = row.size();
    const std::size_t shift = std::min<std::size_t>(count, cols - m_cursor_col);
    this->clearWideOverlap(m_cursor_row, m_cursor_col);
    if (shift < cols - m_cursor_col) {
        stdr::copy_backward(row.subspan(m_cursor_col, cols - m_cursor_col - shift), row.end());
    }
    stdr::fill(row.subspan(m_cursor_col, shift), this->blankCell());
    if (row.back().isWideLead()) { row.back() = this->blankCell(); }
}

void ScreenGrid::deleteChars(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    std::span<Cell> row = this->rowSpan(m_cursor_row);
    const std::size_t cols = row.size();
    const std::size_t remove = std::min<std::size_t>(count, cols - m_cursor_col);
    this->clearWideOverlap(m_cursor_row, m_cursor_col);
    if (m_cursor_col + remove < cols) {
        this->clearWideOverlap(m_cursor_row, static_cast<std::uint16_t>(m_cursor_col + remove));
        stdr::copy(row.subspan(m_cursor_col + remove), row.begin() + m_cursor_col);
    }
    stdr::fill(row.subspan(cols - remove), this->blankCell());
}

void ScreenGrid::scrollUp(std::uint16_t count) noexcept
{
    const bool push_scrollback = (m_active_screen == k_primary_screen and m_scroll_top == 0u);
    this->scrollRegionUp(m_scroll_top, m_scroll_bottom, count, push_scrollback);
}

void ScreenGrid::scrollDown(std::uint16_t count) noexcept
{
    this->scrollRegionDown(m_scroll_top, m_scroll_bottom, count);
}

bool ScreenGrid::enterAlternateScreen(bool save_cursor_first) noexcept
{
    if (m_active_screen == k_alt_screen) { return true; }
    const std::size_t cur_cells = static_cast<std::size_t>(m_size.getCols()) * m_size.getRows();
    const std::size_t cur_rows = m_size.getRows();
    const bool alt_empty = m_cells[k_alt_screen].empty();
    const bool alt_wrong_size = (m_cells[k_alt_screen].size() != cur_cells or m_row_wrapped[k_alt_screen].size() != cur_rows);
    if (alt_wrong_size) {
        std::size_t reserve_cells = cur_cells;
        std::size_t reserve_rows = cur_rows;
        if (m_reserve_max_size) {
            reserve_cells = std::max(cur_cells, static_cast<std::size_t>(m_max_size.getCols()) * m_max_size.getRows());
            reserve_rows = std::max(cur_rows, static_cast<std::size_t>(m_max_size.getRows()));
        }
        try {
            if (reserve_cells > m_cells[k_alt_screen].capacity()) { m_cells[k_alt_screen].reserve(reserve_cells); }
            if (reserve_rows > m_row_wrapped[k_alt_screen].capacity()) { m_row_wrapped[k_alt_screen].reserve(reserve_rows); }
            m_cells[k_alt_screen].assign(cur_cells, Cell {});
            m_row_wrapped[k_alt_screen].assign(cur_rows, 0u);
        } catch (...) {
            if (alt_empty) {
                m_cells[k_alt_screen].clear();
                m_cells[k_alt_screen].shrink_to_fit();
                m_row_wrapped[k_alt_screen].clear();
                m_row_wrapped[k_alt_screen].shrink_to_fit();
            }
            return false;
        }
    } else {
        stdr::fill(m_cells[k_alt_screen], Cell {});
        stdr::fill(m_row_wrapped[k_alt_screen], static_cast<std::uint8_t>(0u));
    }
    if (save_cursor_first) { this->saveCursor(); }
    m_active_screen = k_alt_screen;
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    m_pending_wrap = false;
    return true;
}

void ScreenGrid::leaveAlternateScreen(bool restore_cursor_after) noexcept
{
    if (m_active_screen != k_alt_screen) { return; }
    m_active_screen = k_primary_screen;
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    m_pending_wrap = false;
    if (restore_cursor_after) { this->restoreCursor(); }
}

void ScreenGrid::setOriginMode(bool enabled) noexcept
{
    m_origin_mode = enabled;
    this->moveCursorTo(0u, 0u, true);
}

void ScreenGrid::copyViewport(
    std::size_t clamped_scroll_offset,
    std::pmr::vector<Cell> & cells_out,
    std::pmr::vector<std::uint8_t> & wrapped_out) const
{
    const std::size_t cols = m_size.getCols();
    const std::size_t rows = m_size.getRows();

    cells_out.resize(cols * rows);
    wrapped_out.resize(rows);

    if (clamped_scroll_offset == 0u) {
        stdr::copy(this->activeCells(), cells_out.begin());
        stdr::copy(this->activeWrapped(), wrapped_out.begin());
        return;
    }

    const std::size_t scrollback_count = m_scrollback.size();
    const std::size_t scrollback_start = scrollback_count - clamped_scroll_offset;
    for (std::size_t row_index = 0u; row_index < rows; ++row_index) {
        const std::span<Cell> dest_row = std::span<Cell> {cells_out}.subspan(row_index * cols, cols);
        if (row_index < clamped_scroll_offset) {
            bool wrapped = false;
            m_scrollback.copyRow(scrollback_start + row_index, dest_row, wrapped);
            wrapped_out[row_index] = static_cast<std::uint8_t>(wrapped);
            continue;
        }
        const std::uint16_t live_row = static_cast<std::uint16_t>(row_index - clamped_scroll_offset);
        stdr::copy(this->rowSpan(live_row), dest_row.begin());
        wrapped_out[row_index] = this->activeWrapped()[live_row];
    }
}

Cell ScreenGrid::blankCell() const noexcept
{
    return Cell {U' ', TextStyle {.m_background = m_style.m_background}, ECellWidthKind::Normal};
}

std::span<Cell> ScreenGrid::rowSpan(std::uint16_t row) noexcept
{
    const std::size_t cols = m_size.getCols();
    return this->activeCells().subspan(static_cast<std::size_t>(row) * cols, cols);
}

std::span<const Cell> ScreenGrid::rowSpan(std::uint16_t row) const noexcept
{
    const std::size_t cols = m_size.getCols();
    return this->activeCells().subspan(static_cast<std::size_t>(row) * cols, cols);
}

void ScreenGrid::clearWideOverlap(std::uint16_t row, std::uint16_t col) noexcept
{
    std::span<Cell> cells = this->rowSpan(row);
    if (cells[col].isWideLead() and col + 1u < cells.size()) {
        cells[col + 1u] = this->blankCell();
    } else if (cells[col].isWideTrail() and col > 0u) {
        cells[col - 1u] = this->blankCell();
    }
}

void ScreenGrid::clearRows(std::uint16_t first_row, std::uint16_t last_row_inclusive) noexcept
{
    const Cell blank = this->blankCell();
    const auto wrapped = this->activeWrapped();
    for (std::uint16_t row_index = first_row; row_index <= last_row_inclusive; ++row_index) {
        stdr::fill(this->rowSpan(row_index), blank);
        wrapped[row_index] = 0u;
    }
}

void ScreenGrid::scrollRegionUp(std::uint16_t top, std::uint16_t bottom, std::uint16_t count, bool push_scrollback) noexcept
{
    const std::uint16_t region_rows = static_cast<std::uint16_t>(bottom - top + 1u);
    const std::uint16_t step = std::min(count, region_rows);
    const auto wrapped = this->activeWrapped();
    if (push_scrollback) {
        for (std::uint16_t i = 0u; i < step; ++i) {
            const auto source_row = static_cast<std::uint16_t>(top + i);
            m_scrollback.pushRow(this->rowSpan(source_row), wrapped[source_row] != 0u);
        }
    }
    for (std::uint16_t row_index = top; row_index + step <= bottom; ++row_index) {
        const auto source_row = static_cast<std::uint16_t>(row_index + step);
        stdr::copy(this->rowSpan(source_row), this->rowSpan(row_index).begin());
        wrapped[row_index] = wrapped[source_row];
    }
    this->clearRows(static_cast<std::uint16_t>(bottom - step + 1u), bottom);
}

void ScreenGrid::scrollRegionDown(std::uint16_t top, std::uint16_t bottom, std::uint16_t count) noexcept
{
    const std::uint16_t region_rows = static_cast<std::uint16_t>(bottom - top + 1u);
    const std::uint16_t step = std::min(count, region_rows);
    const auto wrapped = this->activeWrapped();
    for (int row_index = bottom; row_index >= static_cast<int>(top) + step; --row_index) {
        const auto dest_row = static_cast<std::uint16_t>(row_index);
        const auto source_row = static_cast<std::uint16_t>(row_index - step);
        stdr::copy(this->rowSpan(source_row), this->rowSpan(dest_row).begin());
        wrapped[dest_row] = wrapped[source_row];
    }
    this->clearRows(top, static_cast<std::uint16_t>(top + step - 1u));
}

std::uint16_t ScreenGrid::pushOverflowToScrollback(std::uint16_t new_rows) noexcept
{
    if (m_cursor_row < new_rows) { return 0u; }
    const std::uint16_t overflow = static_cast<std::uint16_t>(m_cursor_row - new_rows + 1u);
    const std::uint16_t old_rows = m_size.getRows();
    const std::size_t cols = m_size.getCols();
    auto & cells = m_cells[k_primary_screen];
    auto & wrapped = m_row_wrapped[k_primary_screen];

    for (std::uint16_t row_index = 0u; row_index < overflow; ++row_index) {
        const std::span<const Cell> row_span = std::span<const Cell> {cells}.subspan(static_cast<std::size_t>(row_index) * cols, cols);
        m_scrollback.pushRow(row_span, wrapped[row_index] != 0u);
    }
    for (std::uint16_t row_index = 0u; row_index + overflow < old_rows; ++row_index) {
        const std::size_t source_offset = static_cast<std::size_t>(row_index + overflow) * cols;
        const std::size_t dest_offset = static_cast<std::size_t>(row_index) * cols;
        stdr::copy(std::span<const Cell> {cells}.subspan(source_offset, cols), std::span<Cell> {cells}.subspan(dest_offset).begin());
        wrapped[row_index] = wrapped[row_index + overflow];
    }
    return overflow;
}

std::uint16_t ScreenGrid::pullRowsFromScrollback(std::uint16_t old_rows, std::uint16_t new_rows) noexcept
{
    if (m_scrollback.size() == 0u) { return 0u; }
    const std::uint16_t pull = static_cast<std::uint16_t>(std::min<std::size_t>(new_rows - old_rows, m_scrollback.size()));
    const std::size_t cols = m_size.getCols();
    auto & cells = m_cells[k_primary_screen];
    auto & wrapped = m_row_wrapped[k_primary_screen];

    for (std::uint16_t idx = old_rows; idx > 0u; --idx) {
        const std::uint16_t source_row = static_cast<std::uint16_t>(idx - 1u);
        const std::uint16_t dest_row = static_cast<std::uint16_t>(source_row + pull);
        const std::size_t source_offset = static_cast<std::size_t>(source_row) * cols;
        const std::size_t dest_offset = static_cast<std::size_t>(dest_row) * cols;
        stdr::copy(std::span<const Cell> {cells}.subspan(source_offset, cols), std::span<Cell> {cells}.subspan(dest_offset).begin());
        wrapped[dest_row] = wrapped[source_row];
    }
    for (std::uint16_t idx = pull; idx > 0u; --idx) {
        const std::uint16_t dest_row = static_cast<std::uint16_t>(idx - 1u);
        bool row_wrapped = false;
        const std::span<Cell> dest = std::span<Cell> {cells}.subspan(static_cast<std::size_t>(dest_row) * cols, cols);
        m_scrollback.popNewestRow(dest, row_wrapped);
        wrapped[dest_row] = static_cast<std::uint8_t>(row_wrapped);
    }
    return pull;
}

void ScreenGrid::resizeBuffer(
    std::pmr::vector<Cell> & cells, std::pmr::vector<std::uint8_t> & wrapped, TerminalSize old_size, TerminalSize new_size) noexcept
{
    const std::size_t old_cols = old_size.getCols();
    const std::size_t old_rows = old_size.getRows();
    const std::size_t new_cols = new_size.getCols();
    const std::size_t new_rows = new_size.getRows();
    const std::size_t copy_rows = std::min(old_rows, new_rows);
    const std::size_t copy_cols = std::min(old_cols, new_cols);

    if (new_cols == old_cols) {
        cells.resize(new_cols * new_rows, Cell {});
        wrapped.resize(new_rows, 0u);
        return;
    }

    // In-place row repack avoids any secondary heap allocation on PMR arenas.
    if (new_cols < old_cols) {
        for (std::size_t row_index = 0u; row_index < copy_rows; ++row_index) {
            const std::size_t source_offset = row_index * old_cols;
            const std::size_t dest_offset = row_index * new_cols;
            if (dest_offset != source_offset) {
                std::copy(
                    cells.begin() + static_cast<std::ptrdiff_t>(source_offset),
                    cells.begin() + static_cast<std::ptrdiff_t>(source_offset + copy_cols),
                    cells.begin() + static_cast<std::ptrdiff_t>(dest_offset));
            }
            if (cells[dest_offset + copy_cols - 1u].isWideLead()) { cells[dest_offset + copy_cols - 1u] = Cell {}; }
        }
        cells.resize(new_cols * new_rows, Cell {});
        wrapped.resize(new_rows, 0u);
        return;
    }

    cells.resize(new_cols * new_rows, Cell {});
    for (std::size_t idx = copy_rows; idx > 0u; --idx) {
        const std::size_t row_index = idx - 1u;
        const std::size_t source_offset = row_index * old_cols;
        const std::size_t dest_offset = row_index * new_cols;
        std::copy_backward(
            cells.begin() + static_cast<std::ptrdiff_t>(source_offset),
            cells.begin() + static_cast<std::ptrdiff_t>(source_offset + copy_cols),
            cells.begin() + static_cast<std::ptrdiff_t>(dest_offset + copy_cols));
        std::fill(
            cells.begin() + static_cast<std::ptrdiff_t>(dest_offset + copy_cols),
            cells.begin() + static_cast<std::ptrdiff_t>(dest_offset + new_cols),
            Cell {});
    }
    wrapped.resize(new_rows, 0u);
}

} // namespace lcf::vterm::details
