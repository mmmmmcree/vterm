#pragma once

#include <vterm/config/macros.h>
#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>
#include <vterm/export.h>
#include <vterm/options.h>
#include <vterm/ScreenBuffer.h>
#include <vterm/utils/AnyWakeableRef.h>
#include <vterm/utils/UniqueHandle.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

LCF_VTERM_EXPORT
namespace lcf::vterm {

namespace details {

struct VirtualTerminalImpl;

struct VirtualTerminalImplHandleTraits
{
    static constexpr VirtualTerminalImpl * invalid() noexcept { return nullptr; }
    LCF_VTERM_API static void close(VirtualTerminalImpl * impl_p) noexcept;
};

} // namespace details

class VirtualTerminal
{
    friend LCF_VTERM_API std::expected<VirtualTerminal, std::error_code> make_virtual_terminal(
        const VirtualTerminalOptions &) noexcept;
public:
    using reply_callback_t = std::function<void(std::string_view)>;
public:
    ~VirtualTerminal() noexcept = default;
    VirtualTerminal() noexcept = default;
    VirtualTerminal(const VirtualTerminal &) = delete;
    VirtualTerminal(VirtualTerminal &&) noexcept = default;
    VirtualTerminal & operator=(const VirtualTerminal &) = delete;
    VirtualTerminal & operator=(VirtualTerminal &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl); }
public:
    LCF_VTERM_API void feed(std::string_view utf8_vt_bytes) noexcept;
    LCF_VTERM_API std::error_code resize(TerminalSize size) noexcept;
    LCF_VTERM_API void reset() noexcept;
    LCF_VTERM_API void clearScrollback() noexcept;
    LCF_VTERM_API void flushSynchronizedOutput() noexcept;
    LCF_VTERM_API void setWakeTarget(WakeTargetKind wake_target_kind, AnyWakeableRef wake_target) noexcept;
    LCF_VTERM_API void setReplyCallback(reply_callback_t callback) noexcept;
    LCF_VTERM_API std::size_t readReplies(std::span<char> dest) noexcept;
    LCF_VTERM_API EncodedInput encodeKey(KeyEvent event) const noexcept;
    LCF_VTERM_API std::error_code encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept;
    LCF_VTERM_API EncodedInput encodeMouse(MouseEvent event) const noexcept;
    LCF_VTERM_API EncodedInput encodeFocus(bool focused) const noexcept;
    LCF_VTERM_API std::uint64_t getRevision() const noexcept;
    LCF_VTERM_API TerminalSnapshot getSnapshot() const noexcept;
    LCF_VTERM_API ScreenBufferCapacity getScreenBufferCapacity() const noexcept;
    LCF_VTERM_API std::expected<bool, std::error_code> readScreen(
        ScreenBuffer & target, std::size_t scroll_offset = 0u) const noexcept;
private:
    details::VirtualTerminalImpl & getImpl() const noexcept;
private:
    UniqueHandle<details::VirtualTerminalImpl *, details::VirtualTerminalImplHandleTraits> m_impl {};
};

[[nodiscard]] LCF_VTERM_API std::expected<VirtualTerminal, std::error_code> make_virtual_terminal(
    const VirtualTerminalOptions & options = {}) noexcept;

} // namespace lcf::vterm
