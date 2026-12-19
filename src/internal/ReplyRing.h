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
        const std::size_t cap = m_storage.size();
        const std::size_t n = bytes.size();
        if (n == 0u or n > cap - m_size) { return 0u; }
        const std::size_t tail = (m_head + m_size) % cap;
        const std::size_t first = std::min(n, cap - tail);
        std::ranges::copy(bytes.substr(0u, first), m_storage.begin() + static_cast<std::ptrdiff_t>(tail));
        if (const std::size_t second = n - first; second > 0u) { std::ranges::copy(bytes.substr(first, second), m_storage.begin()); }
        m_size += n;
        return n;
    }
    std::size_t pop(std::span<char> dest) noexcept
    {
        const std::size_t cap = m_storage.size();
        const std::size_t n = std::min(dest.size(), m_size);
        if (n == 0u) { return 0u; }
        const std::size_t first = std::min(n, cap - m_head);
        const std::span<const char> src {m_storage};
        std::ranges::copy(src.subspan(m_head, first), dest.begin());
        if (const std::size_t second = n - first; second > 0u) { std::ranges::copy(src.first(second), dest.subspan(first).begin()); }
        m_head = (m_head + n) % cap;
        m_size -= n;
        if (m_size == 0u) { m_head = 0u; }
        return n;
    }
    void clear() noexcept { m_head = 0u; m_size = 0u; }
    std::size_t size() const noexcept { return m_size; }
private:
    std::pmr::vector<char> m_storage;
    std::size_t m_head = 0;
    std::size_t m_size = 0;
};

} // namespace lcf::vterm::details
