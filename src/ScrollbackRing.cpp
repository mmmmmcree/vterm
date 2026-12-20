#include "internal/ScrollbackRing.h"

#include <algorithm>
#include <ranges>

namespace lcf::vterm::details {

namespace stdr = std::ranges;

namespace {

std::size_t trimmed_cell_count(std::span<const Cell> cells) noexcept
{
    std::size_t end = cells.size();
    while (end > 0u and cells[end - 1u].isBlank()) { --end; }
    return end;
}

} // namespace

void ScrollbackRing::pushRow(std::span<const Cell> row_cells, bool wrapped) noexcept
{
    if (not this->ensureAllocated()) { return; }

    std::size_t count = trimmed_cell_count(row_cells);
    if (count > m_cells.size()) { count = m_cells.size(); }
    if (m_row_count == m_rows.size()) { this->evictOldestRow(); }

    std::size_t reserved = 0u;
    std::size_t offset = 0u;
    if (count > 0u) {
        offset = this->reserveCells(count, reserved);
        stdr::copy(row_cells.first(count), m_cells.begin() + static_cast<std::ptrdiff_t>(offset));
    }

    const std::size_t slot_index = (m_row_head + m_row_count) % m_rows.size();
    m_rows[slot_index] = RowSlot {
        .m_cell_offset = static_cast<std::uint32_t>(offset),
        .m_cell_count = static_cast<std::uint32_t>(count),
        .m_cell_reserved = static_cast<std::uint32_t>(reserved),
        .m_wrapped = wrapped,
    };
    ++m_row_count;
}

bool ScrollbackRing::popNewestRow(std::span<Cell> dest, bool & wrapped) noexcept
{
    if (m_row_count == 0u or m_rows.empty()) { return false; }
    const std::size_t newest_idx = (m_row_head + m_row_count - 1u) % m_rows.size();
    this->copyRow(m_row_count - 1u, dest, wrapped);
    const RowSlot & newest = m_rows[newest_idx];
    --m_row_count;
    if (m_row_count == 0u) {
        m_row_head = 0u;
        m_cell_head = 0u;
        m_cell_tail = 0u;
        m_cell_used = 0u;
        return true;
    }
    if (newest.m_cell_reserved > 0u and not m_cells.empty()) {
        const std::size_t cap = m_cells.size();
        m_cell_tail = (m_cell_tail + cap - (newest.m_cell_reserved % cap)) % cap;
        m_cell_used -= newest.m_cell_reserved;
    }
    return true;
}

void ScrollbackRing::copyRow(std::size_t logical_index, std::span<Cell> dest, bool & wrapped) const noexcept
{
    stdr::fill(dest, Cell {});
    wrapped = false;
    if (logical_index >= m_row_count or m_rows.empty()) { return; }

    const RowSlot & slot = m_rows[(m_row_head + logical_index) % m_rows.size()];
    wrapped = slot.m_wrapped;
    const std::size_t count = std::min<std::size_t>(slot.m_cell_count, dest.size());
    if (count == 0u) { return; }

    const std::span<const Cell> source = std::span<const Cell> {m_cells}.subspan(slot.m_cell_offset, count);
    stdr::copy(source, dest.begin());
    // Clear orphaned wide-lead at the right clip edge when destination is narrower than original row.
    if (count == dest.size() and dest.back().isWideLead()) { dest.back() = Cell {}; }
}

void ScrollbackRing::clear() noexcept
{
    m_row_head = 0u;
    m_row_count = 0u;
    m_cell_head = 0u;
    m_cell_tail = 0u;
    m_cell_used = 0u;
}

bool ScrollbackRing::ensureAllocated() noexcept
{
    if (m_max_lines == 0u) { return false; }
    if (not m_rows.empty()) { return true; }
    try {
        m_rows.assign(m_max_lines, RowSlot {});
        if (m_cell_capacity > 0u) { m_cells.assign(m_cell_capacity, Cell {}); }
        return true;
    } catch (...) {
        m_rows.clear();
        m_rows.shrink_to_fit();
        m_cells.clear();
        m_cells.shrink_to_fit();
        return false;
    }
}

void ScrollbackRing::evictOldestRow() noexcept
{
    if (m_row_count == 0u) { return; }
    const RowSlot & oldest = m_rows[m_row_head];
    m_row_head = (m_row_head + 1u) % m_rows.size();
    --m_row_count;
    if (oldest.m_cell_reserved == 0u or m_cells.empty()) { return; }
    m_cell_head = (m_cell_head + oldest.m_cell_reserved) % m_cells.size();
    m_cell_used -= oldest.m_cell_reserved;
    if (m_row_count == 0u) {
        m_cell_head = 0u;
        m_cell_tail = 0u;
        m_cell_used = 0u;
    }
}

std::size_t ScrollbackRing::reserveCells(std::size_t count, std::size_t & reserved_out) noexcept
{
    const std::size_t cap = m_cells.size();
    while (true) {
        const std::size_t contiguous_tail = cap - m_cell_tail;
        std::size_t needed = count;
        std::size_t offset = m_cell_tail;
        if (count > contiguous_tail) {
            needed += contiguous_tail;
            offset = 0u;
        }
        if (needed <= cap - m_cell_used) {
            m_cell_tail = (offset + count) % cap;
            m_cell_used += needed;
            reserved_out = needed;
            return offset;
        }
        if (m_row_count == 0u) {
            m_cell_head = 0u;
            m_cell_tail = count % cap;
            m_cell_used = count;
            reserved_out = count;
            return 0u;
        }
        this->evictOldestRow();
    }
}

} // namespace lcf::vterm::details
