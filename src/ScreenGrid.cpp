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
    std::size_t scrollback_cells) :
    m_size(initial_size),
    m_max_size(max_size),
    m_primary_cells(std::addressof(resource)),
    m_alt_cells(std::addressof(resource)),
    m_primary_wrapped(std::addressof(resource)),
    m_alt_wrapped(std::addressof(resource)),
    m_scrollback(resource, max_scrollback_lines, scrollback_cells)
{
    const std::size_t max_cells = static_cast<std::size_t>(max_size.getCols()) * max_size.getRows();
    const std::size_t cur_cells = static_cast<std::size_t>(initial_size.getCols()) * initial_size.getRows();
    m_primary_cells.reserve(max_cells);
    m_alt_cells.reserve(max_cells);
    m_primary_wrapped.reserve(max_size.getRows());
    m_alt_wrapped.reserve(max_size.getRows());

    m_primary_cells.assign(cur_cells, Cell {});
    m_alt_cells.assign(cur_cells, Cell {});
    m_primary_wrapped.assign(initial_size.getRows(), 0u);
    m_alt_wrapped.assign(initial_size.getRows(), 0u);
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(initial_size.getRows() - 1u);
}

std::error_code ScreenGrid::resize(TerminalSize new_size) noexcept
{
    if (not new_size.isValid()) { return make_error_code(errc::invalid_argument); }
    if (new_size == m_size) { return {}; }

    const std::size_t needed_cells = static_cast<std::size_t>(new_size.getCols()) * new_size.getRows();
    try {
        if (needed_cells > m_primary_cells.capacity()) { m_primary_cells.reserve(needed_cells); }
        if (needed_cells > m_alt_cells.capacity()) { m_alt_cells.reserve(needed_cells); }
        if (new_size.getRows() > m_primary_wrapped.capacity()) { m_primary_wrapped.reserve(new_size.getRows()); }
        if (new_size.getRows() > m_alt_wrapped.capacity()) { m_alt_wrapped.reserve(new_size.getRows()); }
    } catch (...) {
        return make_error_code(errc::allocation_failed);
    }

    const TerminalSize old_size = m_size;
    this->resizeBuffer(m_primary_cells, m_primary_wrapped, old_size, new_size);
    this->resizeBuffer(m_alt_cells, m_alt_wrapped, old_size, new_size);

    m_size = new_size;
    m_max_size = {
        std::max(m_max_size.getCols(), new_size.getCols()),
        std::max(m_max_size.getRows(), new_size.getRows()),
    };
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(new_size.getRows() - 1u);
    m_cursor_row = std::min<std::uint16_t>(m_cursor_row, m_scroll_bottom);
    m_cursor_col = std::min<std::uint16_t>(m_cursor_col, static_cast<std::uint16_t>(new_size.getCols() - 1u));
    m_pending_wrap = false;
    return {};
}

void ScreenGrid::reset() noexcept
{
    m_using_alternate = false;
    m_style = {};
    m_cursor_row = 0u;
    m_cursor_col = 0u;
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    m_cursor_shape = CursorShape::eBlock;
    m_cursor_visible = true;
    m_cursor_blinking = true;
    m_auto_wrap = true;
    m_origin_mode = false;
    m_pending_wrap = false;
    m_dec_graphics = false;
    m_saved_primary = {};
    m_saved_alt = {};
    stdr::fill(m_primary_cells, Cell {});
    stdr::fill(m_alt_cells, Cell {});
    stdr::fill(m_primary_wrapped, static_cast<std::uint8_t>(0u));
    stdr::fill(m_alt_wrapped, static_cast<std::uint8_t>(0u));
    m_scrollback.clear();
}

void ScreenGrid::putCodepoint(char32_t codepoint, int width) noexcept
{
    if (width <= 0) { return; }
    const std::uint16_t cols = m_size.getCols();
    const bool wide = (width >= 2 and cols >= 2u);

    if (m_pending_wrap and m_auto_wrap) {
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
        row[m_cursor_col] = Cell {.m_codepoint = codepoint, .m_style = m_style, .m_flags = CellFlags::eWideLead};
        row[m_cursor_col + 1u] = Cell {.m_codepoint = U' ', .m_style = m_style, .m_flags = CellFlags::eWideTrail};
        if (m_cursor_col + 2u >= cols) {
            m_cursor_col = static_cast<std::uint16_t>(cols - 1u);
            m_pending_wrap = m_auto_wrap;
        } else {
            m_cursor_col = static_cast<std::uint16_t>(m_cursor_col + 2u);
        }
        return;
    }

    row[m_cursor_col] = Cell {.m_codepoint = codepoint, .m_style = m_style, .m_flags = CellFlags::eNone};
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
        const bool push_scrollback = (not m_using_alternate and m_scroll_top == 0u);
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
    const std::uint16_t min_row = (respect_origin_mode and m_origin_mode) ? m_scroll_top : static_cast<std::uint16_t>(0u);
    const std::uint16_t max_row = (respect_origin_mode and m_origin_mode)
        ? m_scroll_bottom
        : static_cast<std::uint16_t>(m_size.getRows() - 1u);
    const std::uint32_t target_row = static_cast<std::uint32_t>(min_row) + row;
    m_cursor_row = static_cast<std::uint16_t>(std::min<std::uint32_t>(target_row, max_row));
    m_cursor_col = std::min<std::uint16_t>(col, static_cast<std::uint16_t>(m_size.getCols() - 1u));
}

void ScreenGrid::moveCursorBy(int delta_row, int delta_col) noexcept
{
    m_pending_wrap = false;
    const int min_row = m_origin_mode ? m_scroll_top : 0;
    const int max_row = m_origin_mode ? m_scroll_bottom : static_cast<int>(m_size.getRows() - 1u);
    const int max_col = static_cast<int>(m_size.getCols() - 1u);
    m_cursor_row = static_cast<std::uint16_t>(std::clamp(static_cast<int>(m_cursor_row) + delta_row, min_row, max_row));
    m_cursor_col = static_cast<std::uint16_t>(std::clamp(static_cast<int>(m_cursor_col) + delta_col, 0, max_col));
}

void ScreenGrid::setScrollRegion(std::uint16_t top, std::uint16_t bottom) noexcept
{
    const std::uint16_t last_row = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    const std::uint16_t clamped_top = std::min(top, last_row);
    const std::uint16_t clamped_bottom = (bottom == 0u or bottom > last_row) ? last_row : bottom;
    if (clamped_top >= clamped_bottom) { return; }
    m_scroll_top = clamped_top;
    m_scroll_bottom = clamped_bottom;
    this->moveCursorTo(0u, 0u, true);
}

void ScreenGrid::saveCursor() noexcept
{
    SavedCursorState & slot = m_using_alternate ? m_saved_alt : m_saved_primary;
    slot = SavedCursorState {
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
    const SavedCursorState & slot = m_using_alternate ? m_saved_alt : m_saved_primary;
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
        if (not m_using_alternate) { m_scrollback.clear(); }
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
    if (count == 0u) { return; }
    std::span<Cell> row = this->rowSpan(m_cursor_row);
    const std::uint16_t end = static_cast<std::uint16_t>(std::min<std::size_t>(row.size(), static_cast<std::size_t>(m_cursor_col) + count));
    this->clearWideOverlap(m_cursor_row, m_cursor_col);
    if (end > m_cursor_col) { this->clearWideOverlap(m_cursor_row, static_cast<std::uint16_t>(end - 1u)); }
    stdr::fill(row.subspan(m_cursor_col, end - m_cursor_col), this->blankCell());
}

void ScreenGrid::insertLines(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    if (count == 0u or m_cursor_row < m_scroll_top or m_cursor_row > m_scroll_bottom) { return; }
    this->scrollRegionDown(m_cursor_row, m_scroll_bottom, count);
}

void ScreenGrid::deleteLines(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    if (count == 0u or m_cursor_row < m_scroll_top or m_cursor_row > m_scroll_bottom) { return; }
    this->scrollRegionUp(m_cursor_row, m_scroll_bottom, count, false);
}

void ScreenGrid::insertChars(std::uint16_t count) noexcept
{
    m_pending_wrap = false;
    if (count == 0u) { return; }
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
    if (count == 0u) { return; }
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
    if (count == 0u) { return; }
    const bool push_scrollback = (not m_using_alternate and m_scroll_top == 0u);
    this->scrollRegionUp(m_scroll_top, m_scroll_bottom, count, push_scrollback);
}

void ScreenGrid::scrollDown(std::uint16_t count) noexcept
{
    if (count == 0u) { return; }
    this->scrollRegionDown(m_scroll_top, m_scroll_bottom, count);
}

void ScreenGrid::enterAlternateScreen(bool save_cursor_first) noexcept
{
    if (save_cursor_first and not m_using_alternate) { this->saveCursor(); }
    if (m_using_alternate) { return; }
    m_using_alternate = true;
    m_scroll_top = 0u;
    m_scroll_bottom = static_cast<std::uint16_t>(m_size.getRows() - 1u);
    m_pending_wrap = false;
    stdr::fill(m_alt_cells, Cell {});
    stdr::fill(m_alt_wrapped, static_cast<std::uint8_t>(0u));
}

void ScreenGrid::leaveAlternateScreen(bool restore_cursor_after) noexcept
{
    if (not m_using_alternate) { return; }
    m_using_alternate = false;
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
    std::size_t requested_scroll_offset,
    std::pmr::vector<Cell> & cells_out,
    std::pmr::vector<std::uint8_t> & wrapped_out,
    std::size_t & actual_scroll_offset_out) const
{
    const std::size_t cols = m_size.getCols();
    const std::size_t rows = m_size.getRows();
    const std::size_t max_offset = this->getScrollbackCount();
    const std::size_t offset = std::min(requested_scroll_offset, max_offset);
    actual_scroll_offset_out = offset;

    cells_out.resize(cols * rows);
    wrapped_out.resize(rows);

    if (offset == 0u) {
        stdr::copy(this->activeCells(), cells_out.begin());
        stdr::copy(this->activeWrapped(), wrapped_out.begin());
        return;
    }

    const std::size_t sb_total = m_scrollback.size();
    const std::size_t sb_start = sb_total - offset;
    for (std::size_t r = 0u; r < rows; ++r) {
        const std::span<Cell> dest_row = std::span<Cell> {cells_out}.subspan(r * cols, cols);
        if (r < offset) {
            bool wrapped = false;
            m_scrollback.copyRow(sb_start + r, dest_row, wrapped);
            wrapped_out[r] = wrapped ? 1u : 0u;
            continue;
        }
        const std::uint16_t live_row = static_cast<std::uint16_t>(r - offset);
        stdr::copy(this->rowSpan(live_row), dest_row.begin());
        wrapped_out[r] = this->activeWrapped()[live_row];
    }
}

Cell ScreenGrid::blankCell() const noexcept
{
    return Cell {.m_codepoint = U' ', .m_style = TextStyle {.m_background = m_style.m_background}, .m_flags = CellFlags::eNone};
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
    for (std::uint16_t r = first_row; r <= last_row_inclusive; ++r) {
        stdr::fill(this->rowSpan(r), blank);
        wrapped[r] = 0u;
    }
}

void ScreenGrid::scrollRegionUp(
    std::uint16_t top, std::uint16_t bottom, std::uint16_t count, bool push_scrollback) noexcept
{
    const std::uint16_t region_rows = static_cast<std::uint16_t>(bottom - top + 1u);
    const std::uint16_t step = std::min(count, region_rows);
    const auto wrapped = this->activeWrapped();
    if (push_scrollback) {
        for (std::uint16_t i = 0u; i < step; ++i) {
            const auto src_row = static_cast<std::uint16_t>(top + i);
            m_scrollback.pushRow(this->rowSpan(src_row), wrapped[src_row] != 0u);
        }
    }
    for (std::uint16_t r = top; r + step <= bottom; ++r) {
        const auto src_row = static_cast<std::uint16_t>(r + step);
        stdr::copy(this->rowSpan(src_row), this->rowSpan(r).begin());
        wrapped[r] = wrapped[src_row];
    }
    this->clearRows(static_cast<std::uint16_t>(bottom - step + 1u), bottom);
}

void ScreenGrid::scrollRegionDown(std::uint16_t top, std::uint16_t bottom, std::uint16_t count) noexcept
{
    const std::uint16_t region_rows = static_cast<std::uint16_t>(bottom - top + 1u);
    const std::uint16_t step = std::min(count, region_rows);
    const auto wrapped = this->activeWrapped();
    for (int r = bottom; r >= static_cast<int>(top) + step; --r) {
        const auto dst_row = static_cast<std::uint16_t>(r);
        const auto src_row = static_cast<std::uint16_t>(r - step);
        stdr::copy(this->rowSpan(src_row), this->rowSpan(dst_row).begin());
        wrapped[dst_row] = wrapped[src_row];
    }
    this->clearRows(top, static_cast<std::uint16_t>(top + step - 1u));
}

void ScreenGrid::resizeBuffer(
    std::pmr::vector<Cell> & cells, std::pmr::vector<std::uint8_t> & wrapped,
    TerminalSize old_size, TerminalSize new_size) noexcept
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
        for (std::size_t r = 0u; r < copy_rows; ++r) {
            const std::size_t src_off = r * old_cols;
            const std::size_t dst_off = r * new_cols;
            if (dst_off != src_off) {
                std::copy(cells.begin() + static_cast<std::ptrdiff_t>(src_off),
                          cells.begin() + static_cast<std::ptrdiff_t>(src_off + copy_cols),
                          cells.begin() + static_cast<std::ptrdiff_t>(dst_off));
            }
            if (copy_cols > 0u and cells[dst_off + copy_cols - 1u].isWideLead()) {
                cells[dst_off + copy_cols - 1u] = Cell {};
            }
        }
        cells.resize(new_cols * new_rows, Cell {});
        wrapped.resize(new_rows, 0u);
        return;
    }

    cells.resize(new_cols * new_rows, Cell {});
    for (std::size_t idx = copy_rows; idx > 0u; --idx) {
        const std::size_t r = idx - 1u;
        const std::size_t src_off = r * old_cols;
        const std::size_t dst_off = r * new_cols;
        std::copy_backward(cells.begin() + static_cast<std::ptrdiff_t>(src_off),
                           cells.begin() + static_cast<std::ptrdiff_t>(src_off + copy_cols),
                           cells.begin() + static_cast<std::ptrdiff_t>(dst_off + copy_cols));
        std::fill(cells.begin() + static_cast<std::ptrdiff_t>(dst_off + copy_cols),
                  cells.begin() + static_cast<std::ptrdiff_t>(dst_off + new_cols),
                  Cell {});
    }
    wrapped.resize(new_rows, 0u);
}

} // namespace lcf::vterm::details
