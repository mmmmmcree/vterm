#pragma once

#include <vterm/declarations/structs.h>
#include <vterm/utils/storage.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <span>
#include <vector>

namespace lcf::vterm::details {

class ScrollbackRing
{
    struct RowSlot
    {
        std::uint32_t m_cell_offset = 0;
        std::uint32_t m_cell_count = 0;
        std::uint32_t m_cell_reserved = 0;
        bool m_wrapped = false;
    };
public:
    static StorageRequirements getStorageRequirements(std::size_t max_lines, std::size_t cell_capacity) noexcept
    {
        return container_overhead(2u) + storage_requirements_of<RowSlot>(max_lines) + storage_requirements_of<Cell>(cell_capacity);
    }
public:
    ScrollbackRing(std::pmr::memory_resource & resource, std::size_t max_lines, std::size_t cell_capacity) :
        m_rows(max_lines, RowSlot {}, std::addressof(resource)),
        m_cells(cell_capacity, Cell {}, std::addressof(resource)) {}
public:
    void pushRow(std::span<const Cell> row_cells, bool wrapped) noexcept;
    bool popNewestRow(std::span<Cell> dest, bool & wrapped) noexcept;
    void copyRow(std::size_t logical_index, std::span<Cell> dest, bool & wrapped) const noexcept;
    void clear() noexcept;
    std::size_t size() const noexcept { return m_row_count; }
    std::size_t capacity() const noexcept { return m_rows.size(); }
private:
    void evictOldestRow() noexcept;
    std::size_t reserveCells(std::size_t count, std::size_t & reserved_out) noexcept;
private:
    std::pmr::vector<RowSlot> m_rows;
    std::pmr::vector<Cell> m_cells;
    std::size_t m_row_head = 0;
    std::size_t m_row_count = 0;
    std::size_t m_cell_head = 0;
    std::size_t m_cell_tail = 0;
    std::size_t m_cell_used = 0;
};

} // namespace lcf::vterm::details
