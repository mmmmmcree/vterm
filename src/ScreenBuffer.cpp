#include <vterm/ScreenBuffer.h>
#include <vterm/error.h>
#include <vterm/utils/storage.h>

#include "internal/unicode_width.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

namespace lcf::vterm {

ScreenBuffer & ScreenBuffer::operator=(ScreenBuffer && other) noexcept
{
    if (this == &other) { return *this; }
    m_source_id = std::exchange(other.m_source_id, 0u);
    m_revision = std::exchange(other.m_revision, 0u);
    m_size = std::exchange(other.m_size, TerminalSize {0u, 0u});
    m_cursor = std::exchange(other.m_cursor, CursorState {});
    m_scrollback_count = std::exchange(other.m_scrollback_count, 0u);
    m_scroll_offset = std::exchange(other.m_scroll_offset, 0u);
    m_modes = std::exchange(other.m_modes, TerminalModeFlags::eNone);
    m_mouse_mode = std::exchange(other.m_mouse_mode, MouseTrackingMode::eNone);
    m_resource_p = other.m_resource_p;
    m_cells = std::move(other.m_cells);
    m_row_wrapped = std::move(other.m_row_wrapped);
    m_title = std::move(other.m_title);
    return *this;
}

std::error_code ScreenBuffer::reserve(ScreenBufferCapacity capacity) noexcept
{
    if (capacity.getMaxCols() == 0u or capacity.getMaxRows() == 0u) {
        return make_error_code(errc::invalid_argument);
    }
    const std::size_t max_cells = static_cast<std::size_t>(capacity.getMaxCols()) * capacity.getMaxRows();
    try {
        m_cells.reserve(max_cells);
        m_row_wrapped.reserve(capacity.getMaxRows());
        m_title.reserve(capacity.getMaxTitleBytes());
    } catch (...) {
        return make_error_code(errc::allocation_failed);
    }
    return {};
}

std::error_code ScreenBuffer::extractText(
    GridPosition start, GridPosition end, std::pmr::string & out) const noexcept
{
    out.clear();
    if (this->empty()) { return {}; }
    if (end < start) { std::swap(start, end); }

    const std::uint16_t max_row = static_cast<std::uint16_t>(this->getRows() - 1u);
    const std::uint16_t max_col = static_cast<std::uint16_t>(this->getCols() - 1u);
    const std::uint16_t first_row = std::min(start.getRow(), max_row);
    const std::uint16_t last_row = std::min(end.getRow(), max_row);

    try {
        for (std::uint16_t row = first_row; row <= last_row; ++row) {
            const std::uint16_t c0 = (row == first_row) ? std::min(start.getCol(), max_col) : static_cast<std::uint16_t>(0u);
            const std::uint16_t c1 = (row == last_row) ? std::min(end.getCol(), max_col) : max_col;
            const std::span<const Cell> cells = this->getRow(row);

            std::size_t line_end = static_cast<std::size_t>(c1) + 1u;
            if (row < last_row and not this->isRowWrapped(row)) {
                while (line_end > c0 and cells[line_end - 1u].m_codepoint == U' ' and not cells[line_end - 1u].isWideTrail()) {
                    --line_end;
                }
            }
            for (std::size_t col = c0; col < line_end; ++col) {
                if (cells[col].isWideTrail()) { continue; }
                details::append_utf8(out, cells[col].m_codepoint);
            }
            if (row < last_row and not this->isRowWrapped(row)) { out.push_back('\n'); }
        }
        return {};
    } catch (...) {
        out.clear();
        return make_error_code(errc::allocation_failed);
    }
}

template <>
StorageRequirements storage_requirements_of<ScreenBuffer>(ScreenBufferCapacity capacity) noexcept
{
    if (capacity.getMaxCols() == 0u or capacity.getMaxRows() == 0u) { return {}; }
    const std::size_t max_cells = static_cast<std::size_t>(capacity.getMaxCols()) * capacity.getMaxRows();
    return details::container_overhead(3u) +
        storage_requirements_of<Cell>(max_cells) +
        storage_requirements_of<std::uint8_t>(capacity.getMaxRows()) +
        storage_requirements_of<char>(capacity.getMaxTitleBytes() + 32u);
}

} // namespace lcf::vterm
