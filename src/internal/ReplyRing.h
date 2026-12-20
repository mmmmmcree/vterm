#pragma once

#include <vterm/declarations/structs.h>
#include <vterm/utils/storage.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <span>
#include <string_view>
#include <vector>

namespace lcf::vterm::details {

class ReplyRing
{
public:
    static StorageRequirements storage_requirements(std::size_t capacity_bytes) noexcept
    {
        return utils::details::container_overhead(1u) + utils::storage_requirements_of<char>(capacity_bytes);
    }
public:
    ReplyRing(std::pmr::memory_resource & resource, std::size_t capacity_bytes) : m_storage(capacity_bytes, '\0', std::addressof(resource)) {}
public:
    std::size_t push(std::string_view bytes) noexcept
    {
        const std::size_t capacity = m_storage.size();
        const std::size_t byte_count = bytes.size();
        if (byte_count == 0u or byte_count > capacity - m_size) { return 0u; }
        const std::size_t tail = (m_head + m_size) % capacity;
        const std::size_t first_chunk = std::min(byte_count, capacity - tail);
        std::ranges::copy(bytes.substr(0u, first_chunk), std::span {m_storage}.subspan(tail).begin());
        if (const std::size_t second_chunk = byte_count - first_chunk; second_chunk > 0u) {
            std::ranges::copy(bytes.substr(first_chunk, second_chunk), m_storage.begin());
        }
        m_size += byte_count;
        return byte_count;
    }
    std::size_t pop(std::span<char> dest) noexcept
    {
        const std::size_t capacity = m_storage.size();
        const std::size_t byte_count = std::min(dest.size(), m_size);
        if (byte_count == 0u) { return 0u; }
        const std::size_t first_chunk = std::min(byte_count, capacity - m_head);
        const std::span<const char> source {m_storage};
        std::ranges::copy(source.subspan(m_head, first_chunk), dest.begin());
        if (const std::size_t second_chunk = byte_count - first_chunk; second_chunk > 0u) {
            std::ranges::copy(source.first(second_chunk), dest.subspan(first_chunk).begin());
        }
        m_head = (m_head + byte_count) % capacity;
        m_size -= byte_count;
        if (m_size == 0u) { m_head = 0u; }
        return byte_count;
    }
    void clear() noexcept { m_head = 0u; m_size = 0u; }
    std::size_t size() const noexcept { return m_size; }
private:
    std::pmr::vector<char> m_storage;
    std::size_t m_head = 0;
    std::size_t m_size = 0;
};

} // namespace lcf::vterm::details
