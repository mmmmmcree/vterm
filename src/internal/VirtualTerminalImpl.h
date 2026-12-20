#pragma once

#include <vterm/declarations/enums.h>
#include <vterm/declarations/structs.h>
#include <vterm/options.h>
#include <vterm/ScreenBuffer.h>
#include <vterm/utils/AnyWakeableRef.h>

#include "internal/ReplyRing.h"
#include "internal/ScreenGrid.h"
#include "internal/VtParser.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory_resource>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace lcf::vterm::details {

inline constexpr std::size_t k_title_storage_slack = 32u;

constexpr bool has_valid_options(const VirtualTerminalOptions & options) noexcept
{
    constexpr std::size_t k_max_u32 = std::numeric_limits<std::uint32_t>::max();
    return not options.getSize().isEmpty() and
        options.getReplyBufferBytes() > 0u and
        options.getReplyBufferBytes() <= k_max_u32 and
        options.getMaxScrollbackLines() <= k_max_u32 and
        options.getScrollbackCellCapacity() <= k_max_u32;
}

struct VirtualTerminalImpl final : public VtSink
{
    static constexpr std::size_t k_wake_target_count = 3u;
    static constexpr std::size_t k_kitty_stack_depth = 8u;
public:
    VirtualTerminalImpl(std::pmr::memory_resource & resource, const VirtualTerminalOptions & options);
    VirtualTerminalImpl(const VirtualTerminalImpl &) = delete;
    VirtualTerminalImpl & operator=(const VirtualTerminalImpl &) = delete;
public:
    std::pmr::memory_resource & getMemoryResource() const noexcept { return m_resource; }
    void feed(std::string_view utf8_vt_bytes) noexcept;
    std::error_code resize(TerminalSize size) noexcept;
    std::error_code resizeAndFeed(TerminalSize size, std::string_view utf8_vt_bytes) noexcept;
    void reset() noexcept;
    void clearScrollback() noexcept;
    void flushSynchronizedOutput() noexcept;
    void setWakeTarget(EWakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept;
    std::size_t readReplies(std::span<char> dest) noexcept;
    EncodedInput encodeKey(KeyEvent event) const noexcept;
    std::error_code encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept;
    EncodedInput encodeMouse(MouseEvent event) const noexcept;
    EncodedInput encodeFocus(bool focused) const noexcept;
    TerminalSnapshot getSnapshot() const noexcept;
    std::string copyWorkingDirectory() const;
    ScreenBufferCapacity getScreenBufferCapacity() const noexcept;
    std::expected<EReadStatus, std::error_code> readScreen(ScreenBuffer & target, std::size_t scroll_offset) const noexcept;
public:
    void onPrint(char32_t codepoint) noexcept override;
    void onExecute(unsigned char control_byte) noexcept override;
    void onEsc(char intermediate, char final_byte) noexcept override;
    void onCsi(const CsiSequence & seq) noexcept override;
    void onOsc(std::string_view payload) noexcept override;
private:
    struct FeedWakeFlags
    {
        bool m_screen = false;
        bool m_reply = false;
        bool m_bell = false;
    };

    template <EWakeTargetKind wake_target_kind>
    void notifyWakeTarget() const noexcept;
    FeedWakeFlags feedUnlocked(std::string_view utf8_vt_bytes) noexcept;
    void resetStateUnlocked(bool reset_parser) noexcept;
    bool setModeFlagUnlocked(ETerminalModeFlags flag, bool enabled) noexcept;
    void syncGridModesUnlocked() noexcept;
    void handlePrivateCsi(const CsiSequence & seq) noexcept;
    void handleDecPrivateMode(std::uint16_t mode, bool enabled) noexcept;
    void handleDecRequestMode(std::uint16_t mode) noexcept;
    void handleKittyKeyboardCsi(const CsiSequence & seq) noexcept;
    void handleDeviceStatusReport(std::uint16_t code) noexcept;
    void handleCursorStyle(std::uint16_t ps) noexcept;
    void queueOscColorReply(unsigned osc_code, Rgb rgb) noexcept;
    void queueReply(std::string_view bytes) noexcept;
    std::uint32_t activeKittyFlagsUnlocked() const noexcept;
private:
    std::uint64_t m_instance_id = 0;
    std::pmr::memory_resource & m_resource;
    mutable std::shared_mutex m_mutex {};
    mutable std::mutex m_wake_mutex {};
    ScreenGrid m_grid;
    VtParser m_parser {};
    ReplyRing m_reply_ring;
    std::pmr::string m_title;
    std::pmr::string m_working_directory;
    Rgb m_default_foreground {};
    Rgb m_default_background {};
    char32_t m_last_printed = U' ';
    ETerminalModeFlags m_modes = ETerminalModeFlags::AutoWrap | ETerminalModeFlags::CursorVisible;
    EMouseTrackingMode m_mouse_mode = EMouseTrackingMode::None;
    bool m_sync_dirty = false;
    std::size_t m_sync_bytes = 0;
    std::array<std::uint32_t, k_kitty_stack_depth> m_kitty_stack {};
    std::size_t m_kitty_depth = 0;
    std::uint64_t m_bell_count = 0;
    bool m_batch_bell = false;
    bool m_batch_reply = false;
    bool m_batch_mutated = false;
    std::atomic<std::uint64_t> m_revision {0};
    std::array<utils::AnyWakeableRef, k_wake_target_count> m_wake_targets {};
};

} // namespace lcf::vterm::details
