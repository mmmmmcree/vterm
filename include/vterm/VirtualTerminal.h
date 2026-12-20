#pragma once

#include <vterm/config/macros.h>
#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>
#include <vterm/export.h>
#include <vterm/options.h>
#include <vterm/ScreenBuffer.h>
#include <vterm/utils/AnyWakeableRef.h>
#include <vterm/utils/handle.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

LCF_VTERM_EXPORT
namespace lcf::vterm {

namespace details { struct VirtualTerminalImpl; }

} // namespace lcf::vterm

LCF_VTERM_EXPORT
namespace lcf::vterm::utils {

template <>
struct unique_handle_traits<vterm::details::VirtualTerminalImpl *>
{
    LCF_VTERM_API static void destroy(vterm::details::VirtualTerminalImpl * impl_p) noexcept;
};

} // namespace lcf::vterm::utils

LCF_VTERM_EXPORT
namespace lcf::vterm {

class VirtualTerminal
{
    friend LCF_VTERM_API std::expected<VirtualTerminal, std::error_code> make_virtual_terminal(const VirtualTerminalOptions &) noexcept;
public:
    ~VirtualTerminal() noexcept = default;
    VirtualTerminal() noexcept = default;
    VirtualTerminal(const VirtualTerminal &) = delete;
    VirtualTerminal(VirtualTerminal &&) noexcept = default;
    VirtualTerminal & operator=(const VirtualTerminal &) = delete;
    VirtualTerminal & operator=(VirtualTerminal &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl_uh); }
public:
    LCF_VTERM_API void feed(std::string_view utf8_vt_bytes) noexcept;
    LCF_VTERM_API std::error_code resize(TerminalSize size) noexcept;
    LCF_VTERM_API std::error_code resizeAndFeed(TerminalSize size, std::string_view utf8_vt_bytes) noexcept;
    LCF_VTERM_API void reset() noexcept;
    LCF_VTERM_API void clearScrollback() noexcept;
    LCF_VTERM_API void flushSynchronizedOutput() noexcept;
    LCF_VTERM_API void setWakeTarget(EWakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept;
    LCF_VTERM_API std::size_t readReplies(std::span<char> dest) noexcept;
    LCF_VTERM_API EncodedInput encodeKey(KeyEvent event) const noexcept;
    LCF_VTERM_API std::error_code encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept;
    LCF_VTERM_API EncodedInput encodeMouse(MouseEvent event) const noexcept;
    LCF_VTERM_API EncodedInput encodeFocus(bool focused) const noexcept;
    LCF_VTERM_API TerminalSnapshot getSnapshot() const noexcept;
    LCF_VTERM_API std::string copyWorkingDirectory() const;
    LCF_VTERM_API ScreenBufferCapacity getScreenBufferCapacity() const noexcept;
    LCF_VTERM_API std::expected<EReadStatus, std::error_code> readScreen(ScreenBuffer & target, std::size_t scroll_offset = 0u) const noexcept;
private:
    utils::UniqueHandle<details::VirtualTerminalImpl *> m_impl_uh {};
};

[[nodiscard]] LCF_VTERM_API std::expected<VirtualTerminal, std::error_code> make_virtual_terminal(const VirtualTerminalOptions & options = {}) noexcept;

} // namespace lcf::vterm
