#pragma once

#include <vterm/config/macros.h>
#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>
#include <vterm/export.h>
#include <vterm/utils/enum_flags.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

LCF_VTERM_EXPORT
namespace lcf::vterm {

namespace details { struct VirtualTerminalImpl; }

// Caller-owned lock-free 2D terminal screen snapshot.
// Pass to VirtualTerminal::readScreen(buffer, scroll_offset); no lock is held after readScreen() returns.
class ScreenBuffer
{
    friend struct details::VirtualTerminalImpl;
public:
    ~ScreenBuffer() noexcept = default;
    ScreenBuffer() noexcept : ScreenBuffer(*std::pmr::get_default_resource()) {}
    explicit ScreenBuffer(std::pmr::memory_resource & resource) noexcept :
        m_resource_p(std::addressof(resource)),
        m_cells(m_resource_p),
        m_row_wrapped(m_resource_p),
        m_title(m_resource_p),
        m_working_directory(m_resource_p) {}
    ScreenBuffer(const ScreenBuffer &) = delete;
    ScreenBuffer & operator=(const ScreenBuffer &) = delete;
    ScreenBuffer(ScreenBuffer && other) noexcept :
        m_resource_p(other.m_resource_p),
        m_source_id(std::exchange(other.m_source_id, 0u)),
        m_revision(std::exchange(other.m_revision, 0u)),
        m_size(std::exchange(other.m_size, TerminalSize {0u, 0u})),
        m_cursor(std::exchange(other.m_cursor, CursorState {})),
        m_scrollback_count(std::exchange(other.m_scrollback_count, 0u)),
        m_scroll_offset(std::exchange(other.m_scroll_offset, 0u)),
        m_modes(std::exchange(other.m_modes, TerminalModeFlags::eNone)),
        m_mouse_mode(std::exchange(other.m_mouse_mode, MouseTrackingMode::eNone)),
        m_cells(std::move(other.m_cells)),
        m_row_wrapped(std::move(other.m_row_wrapped)),
        m_title(std::move(other.m_title)),
        m_working_directory(std::move(other.m_working_directory)) {}
    LCF_VTERM_API ScreenBuffer & operator=(ScreenBuffer && other) noexcept;
public:
    LCF_VTERM_API std::error_code reserve(ScreenBufferCapacity capacity) noexcept;
    void clear() noexcept
    {
        m_source_id = 0u;
        m_revision = 0u;
        m_size = {0u, 0u};
        m_cursor = {};
        m_scrollback_count = 0u;
        m_scroll_offset = 0u;
        m_modes = TerminalModeFlags::eNone;
        m_mouse_mode = MouseTrackingMode::eNone;
        m_cells.clear();
        m_row_wrapped.clear();
        m_title.clear();
        m_working_directory.clear();
    }
public:
    std::pmr::memory_resource & getMemoryResource() const noexcept { return *m_resource_p; }
    std::uint64_t getRevision() const noexcept { return m_revision; }
    TerminalSize getSize() const noexcept { return m_size; }
    std::uint16_t getCols() const noexcept { return m_size.getCols(); }
    std::uint16_t getRows() const noexcept { return m_size.getRows(); }
    bool isEmpty() const noexcept { return m_cells.empty(); }
    CursorState getCursor() const noexcept { return m_cursor; }
    std::size_t getScrollbackCount() const noexcept { return m_scrollback_count; }
    std::size_t getScrollOffset() const noexcept { return m_scroll_offset; }
    TerminalModeFlags getModes() const noexcept { return m_modes; }
    MouseTrackingMode getMouseMode() const noexcept { return m_mouse_mode; }
    bool isAlternateScreen() const noexcept { return utils::has_flags(m_modes, TerminalModeFlags::eAlternateScreen); }
    bool isBracketedPasteEnabled() const noexcept { return utils::has_flags(m_modes, TerminalModeFlags::eBracketedPaste); }
    bool isFocusReportingEnabled() const noexcept { return utils::has_flags(m_modes, TerminalModeFlags::eFocusReporting); }
    bool isMouseTrackingEnabled() const noexcept { return m_mouse_mode != MouseTrackingMode::eNone; }
    std::string_view getTitle() const noexcept { return m_title; }
    std::string_view getWorkingDirectory() const noexcept { return m_working_directory; }
    LCF_VTERM_API std::error_code extractText(GridPosition start, GridPosition end, std::pmr::string & out) const noexcept;
    std::span<const Cell> getRow(std::size_t row) const noexcept
    {
        const std::size_t cols = m_size.getCols();
        const std::size_t offset = row * cols;
        if (row >= m_size.getRows() or offset + cols > m_cells.size()) { return {}; }
        return std::span<const Cell> {m_cells}.subspan(offset, cols);
    }
    bool isRowWrapped(std::size_t row) const noexcept { return row < m_row_wrapped.size() and m_row_wrapped[row] != 0u; }
    const Cell & getCell(std::size_t row, std::size_t col) const noexcept { return m_cells[row * m_size.getCols() + col]; }
private:
    std::pmr::memory_resource * m_resource_p;
    std::uint64_t m_source_id = 0;
    std::uint64_t m_revision = 0;
    TerminalSize m_size {0u, 0u};
    CursorState m_cursor {};
    std::size_t m_scrollback_count = 0;
    std::size_t m_scroll_offset = 0;
    TerminalModeFlags m_modes = TerminalModeFlags::eNone;
    MouseTrackingMode m_mouse_mode = MouseTrackingMode::eNone;
    std::pmr::vector<Cell> m_cells;
    std::pmr::vector<std::uint8_t> m_row_wrapped;
    std::pmr::string m_title;
    std::pmr::string m_working_directory;
};

} // namespace lcf::vterm
