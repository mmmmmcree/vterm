#include <vterm/ScreenBuffer.h>
#include <vterm/error.h>
#include <vterm/utils/storage.h>

#include "internal/VirtualTerminalImpl.h"
#include "internal/unicode_width.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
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
    std::destroy_at(std::addressof(m_cells));
    std::destroy_at(std::addressof(m_row_wrapped));
    std::destroy_at(std::addressof(m_title));
    std::destroy_at(std::addressof(m_working_directory));
    m_resource_p = other.m_resource_p;
    std::construct_at(std::addressof(m_cells), std::move(other.m_cells));
    std::construct_at(std::addressof(m_row_wrapped), std::move(other.m_row_wrapped));
    std::construct_at(std::addressof(m_title), std::move(other.m_title));
    std::construct_at(std::addressof(m_working_directory), std::move(other.m_working_directory));
    return *this;
}

std::error_code ScreenBuffer::reserve(ScreenBufferCapacity capacity) noexcept
{
    if (capacity.getMaxCols() == 0u or capacity.getMaxRows() == 0u) { return make_error_code(errc::invalid_argument); }
    const std::size_t max_cells = static_cast<std::size_t>(capacity.getMaxCols()) * capacity.getMaxRows();
    try {
        m_cells.reserve(max_cells);
        m_row_wrapped.reserve(capacity.getMaxRows());
        m_title.reserve(capacity.getMaxTitleBytes());
        m_working_directory.reserve(capacity.getMaxWorkingDirectoryBytes());
    } catch (...) {
        return make_error_code(errc::allocation_failed);
    }
    return {};
}

std::error_code ScreenBuffer::extractText(GridPosition start, GridPosition end, std::pmr::string & out) const noexcept
{
    out.clear();
    if (this->isEmpty()) { return {}; }
    if (end < start) { std::swap(start, end); }

    const std::uint16_t max_row = static_cast<std::uint16_t>(this->getRows() - 1u);
    const std::uint16_t max_col = static_cast<std::uint16_t>(this->getCols() - 1u);
    const std::size_t first_row = std::min(start.getRow(), max_row);
    const std::size_t last_row = std::min(end.getRow(), max_row);

    const std::size_t cols = this->getCols();
    try {
        for (std::size_t row_index = first_row; row_index <= last_row; ++row_index) {
            std::uint16_t begin_col = 0u;
            if (row_index == first_row) { begin_col = std::min(start.getCol(), max_col); }
            std::uint16_t end_col = max_col;
            if (row_index == last_row) { end_col = std::min(end.getCol(), max_col); }
            const std::span<const Cell> row_cells = std::span<const Cell> {m_cells}.subspan(row_index * cols, cols);
            const bool hard_break = row_index < last_row and not this->isRowWrapped(row_index);

            std::size_t line_end = static_cast<std::size_t>(end_col) + 1u;
            if (hard_break) {
                while (line_end > begin_col and row_cells[line_end - 1u].getCodepoint() == U' ' and not row_cells[line_end - 1u].isWideTrail()) {
                    --line_end;
                }
            }
            for (std::size_t col = begin_col; col < line_end; ++col) {
                if (row_cells[col].isWideTrail()) { continue; }
                details::append_utf8(out, row_cells[col].getCodepoint());
            }
            if (hard_break) { out.push_back('\n'); }
        }
        return {};
    } catch (...) {
        out.clear();
        return make_error_code(errc::allocation_failed);
    }
}

namespace utils::details {

StorageRequirements screen_buffer_storage_requirements(ScreenBufferCapacity capacity) noexcept
{
    if (capacity.getMaxCols() == 0u or capacity.getMaxRows() == 0u) { return {}; }
    const std::size_t max_cells = static_cast<std::size_t>(capacity.getMaxCols()) * capacity.getMaxRows();
    return container_overhead(4u) + storage_requirements_of<Cell>(max_cells) +
        storage_requirements_of<std::uint8_t>(capacity.getMaxRows()) +
        storage_requirements_of<char>(capacity.getMaxTitleBytes()) +
        storage_requirements_of<char>(vterm::details::k_title_storage_slack) +
        storage_requirements_of<char>(capacity.getMaxWorkingDirectoryBytes()) +
        storage_requirements_of<char>(vterm::details::k_title_storage_slack);
}

} // namespace utils::details

} // namespace lcf::vterm
