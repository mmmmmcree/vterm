#pragma once

#include <vterm/config/defaults.h>
#include <vterm/config/macros.h>
#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>
#include <vterm/utils/AnyWakeableRef.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <utility>

LCF_VTERM_EXPORT
namespace lcf::vterm {

class VirtualTerminalOptions
{
    using Self = VirtualTerminalOptions;
    static constexpr std::size_t k_wake_target_count = 3u;
public:
    constexpr ~VirtualTerminalOptions() noexcept = default;
    constexpr VirtualTerminalOptions() noexcept = default;
    constexpr VirtualTerminalOptions(const VirtualTerminalOptions &) = default;
    constexpr VirtualTerminalOptions(VirtualTerminalOptions &&) noexcept = default;
    constexpr VirtualTerminalOptions & operator=(const VirtualTerminalOptions &) = default;
    constexpr VirtualTerminalOptions & operator=(VirtualTerminalOptions &&) noexcept = default;
public:
    constexpr Self & setSize(TerminalSize size) noexcept { m_size = size; return *this; }
    constexpr Self & setMaxSize(TerminalSize max_size) noexcept { m_max_size = max_size; return *this; }
    constexpr Self & setMaxScrollbackLines(std::size_t max_lines) noexcept { m_max_scrollback_lines = max_lines; return *this; }
    constexpr Self & setScrollbackCellCapacity(std::size_t cell_capacity) noexcept { m_scrollback_cell_capacity = cell_capacity; return *this; }
    constexpr Self & setReplyBufferBytes(std::size_t bytes) noexcept { m_reply_buffer_bytes = bytes; return *this; }
    constexpr Self & setDefaultForeground(Rgb rgb) noexcept { m_default_foreground = rgb; return *this; }
    constexpr Self & setDefaultBackground(Rgb rgb) noexcept { m_default_background = rgb; return *this; }
    constexpr Self & setWakeTarget(EWakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept
    {
        if (const std::size_t index = std::to_underlying(wake_target_kind); index < m_wake_targets.size()) { m_wake_targets[index] = wake_target; }
        return *this;
    }
    constexpr Self & setMemoryResource(std::pmr::memory_resource & resource) noexcept { m_memory_resource_p = std::addressof(resource); return *this; }
    constexpr Self & clearMemoryResource() noexcept { m_memory_resource_p = nullptr; return *this; }
    // Note: storage_requirements_of<VirtualTerminal>() assumes reserve_max_size == true (monotonic arenas cannot reclaim intermediate resize buffers).
    constexpr Self & setReserveMaxSize(bool reserve) noexcept { m_reserve_max_size = reserve; return *this; }
public:
    constexpr TerminalSize getSize() const noexcept { return m_size; }
    constexpr TerminalSize getMaxSize() const noexcept { return m_max_size; }
    constexpr TerminalSize getEffectiveMaxSize() const noexcept
    {
        return TerminalSize {.m_cols = std::max(m_size.getCols(), m_max_size.getCols()), .m_rows = std::max(m_size.getRows(), m_max_size.getRows())};
    }
    constexpr ScreenBufferCapacity getScreenBufferCapacity() const noexcept
    {
        const TerminalSize max_size = this->getEffectiveMaxSize();
        return ScreenBufferCapacity {
            .m_max_cols = max_size.getCols(),
            .m_max_rows = max_size.getRows(),
            .m_max_title_bytes = config::k_default_title_max_bytes,
            .m_max_working_directory_bytes = config::k_default_working_directory_max_bytes,
        };
    }
    constexpr std::size_t getMaxScrollbackLines() const noexcept { return m_max_scrollback_lines; }
    constexpr std::size_t getScrollbackCellCapacity() const noexcept { return m_scrollback_cell_capacity; }
    constexpr std::size_t getReplyBufferBytes() const noexcept { return m_reply_buffer_bytes; }
    constexpr Rgb getDefaultForeground() const noexcept { return m_default_foreground; }
    constexpr Rgb getDefaultBackground() const noexcept { return m_default_background; }
    constexpr utils::AnyWakeableRef getWakeTarget(EWakeTargetKind wake_target_kind) const noexcept
    {
        if (const std::size_t index = std::to_underlying(wake_target_kind); index < m_wake_targets.size()) { return m_wake_targets[index]; }
        return {};
    }
    std::pmr::memory_resource & getMemoryResource() const noexcept
    {
        if (m_memory_resource_p) { return *m_memory_resource_p; }
        return *std::pmr::get_default_resource();
    }
    constexpr bool shouldReserveMaxSize() const noexcept { return m_reserve_max_size; }
private:
    TerminalSize m_size {.m_cols = config::k_default_cols, .m_rows = config::k_default_rows};
    TerminalSize m_max_size {.m_cols = config::k_default_max_cols, .m_rows = config::k_default_max_rows};
    std::size_t m_max_scrollback_lines = config::k_default_max_scrollback_lines;
    std::size_t m_scrollback_cell_capacity = config::k_default_scrollback_cell_capacity;
    std::size_t m_reply_buffer_bytes = config::k_default_reply_buffer_bytes;
    Rgb m_default_foreground = config::k_default_foreground;
    Rgb m_default_background = config::k_default_background;
    std::array<utils::AnyWakeableRef, k_wake_target_count> m_wake_targets {};
    std::pmr::memory_resource * m_memory_resource_p = nullptr;
    bool m_reserve_max_size = true;
};

} // namespace lcf::vterm
