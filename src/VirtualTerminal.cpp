#include <vterm/VirtualTerminal.h>
#include <vterm/error.h>
#include <vterm/utils/enum_flags.h>
#include <vterm/utils/storage.h>

#include "internal/InputEncoder.h"
#include "internal/ScreenGrid.h"
#include "internal/VtParser.h"
#include "internal/unicode_width.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <ranges>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace lcf::vterm::details {

namespace stdr = std::ranges;

namespace {

constexpr std::size_t k_max_sync_bytes = 256u * 1024u;
constexpr std::size_t k_kitty_stack_depth = 8u;
constexpr std::size_t k_title_storage_slack = 32u;

std::atomic<std::uint64_t> g_next_vterm_id {1u};

constexpr bool has_valid_options(const VirtualTerminalOptions & options) noexcept
{
    return options.getSize().isValid() and
        options.getEffectiveMaxSize().isValid() and
        options.getReplyBufferBytes() > 0u and
        options.getReplyBufferBytes() <= UINT32_MAX and
        options.getMaxScrollbackLines() <= UINT32_MAX and
        options.getScrollbackCellCapacity() <= UINT32_MAX;
}

template <std::size_t N, typename... Args>
std::string_view format_into(std::array<char, N> & buf, std::format_string<Args...> fmt, Args &&... args) noexcept
{
    try {
        const auto res = std::format_to_n(buf.begin(), std::ssize(buf), fmt, std::forward<Args>(args)...);
        const auto len = static_cast<std::size_t>(std::min<std::ptrdiff_t>(res.size, std::ssize(buf)));
        return {buf.data(), len};
    } catch (...) {
        return {};
    }
}

constexpr std::array<TextStyleFlags, 10> k_sgr_set_flags {{
    TextStyleFlags::eNone,
    TextStyleFlags::eBold,
    TextStyleFlags::eDim,
    TextStyleFlags::eItalic,
    TextStyleFlags::eUnderline,
    TextStyleFlags::eNone,
    TextStyleFlags::eNone,
    TextStyleFlags::eInverse,
    TextStyleFlags::eHidden,
    TextStyleFlags::eStrikethrough,
}};

constexpr std::array<TextStyleFlags, 10> k_sgr_clear_flags {{
    TextStyleFlags::eNone,
    TextStyleFlags::eUnderline,
    TextStyleFlags::eBold | TextStyleFlags::eDim,
    TextStyleFlags::eItalic,
    TextStyleFlags::eUnderline,
    TextStyleFlags::eNone,
    TextStyleFlags::eNone,
    TextStyleFlags::eInverse,
    TextStyleFlags::eHidden,
    TextStyleFlags::eStrikethrough,
}};

constexpr std::uint8_t clamp_channel(std::uint16_t v) noexcept { return static_cast<std::uint8_t>(std::min<std::uint16_t>(v, 255u)); }

std::size_t colon_group_end(const CsiSequence & seq, std::size_t start_index) noexcept
{
    std::size_t end = start_index;
    while (end + 1u < seq.m_param_count and seq.hasColonAfter(end)) { ++end; }
    return end;
}

constexpr void assign_mouse_mode(MouseTrackingMode & target, MouseTrackingMode mode, bool enabled) noexcept
{
    target = MouseTrackingMode::eNone;
    if (enabled) { target = mode; }
}

constexpr unsigned decrqm_status(bool enabled) noexcept
{
    if (enabled) { return 1u; }
    return 2u;
}

void apply_extended_color(const CsiSequence & seq, std::size_t & index, Color & target) noexcept
{
    const bool colon_form = seq.hasColonAfter(index);
    std::size_t group_end = seq.m_param_count - 1u;
    if (colon_form) { group_end = colon_group_end(seq, index); }
    if (index >= group_end) { return; }

    const std::uint16_t mode = seq.m_params[++index];
    if (mode == 5u and index < group_end) {
        target = IndexedColor {clamp_channel(seq.m_params[++index])};
        if (colon_form) { index = group_end; }
        return;
    }
    if (mode != 2u) {
        if (colon_form) { index = group_end; }
        return;
    }

    const std::size_t available = group_end - index;
    // ISO 8613-6 colon form (38:2:cs:R:G:B) carries a colorspace parameter before RGB when >= 4 subparams follow.
    if (colon_form and available >= 4u) { ++index; }
    if (group_end - index < 3u) {
        if (colon_form) { index = group_end; }
        return;
    }
    const std::uint8_t r = clamp_channel(seq.m_params[index + 1u]);
    const std::uint8_t g = clamp_channel(seq.m_params[index + 2u]);
    const std::uint8_t b = clamp_channel(seq.m_params[index + 3u]);
    if (colon_form) { index = group_end; }
    else { index += 3u; }
    target = Color {r, g, b};
}

void apply_sgr_sequence(TextStyle & style, const CsiSequence & seq) noexcept
{
    if (seq.m_param_count == 0u) { style = {}; return; }
    for (std::size_t i = 0u; i < seq.m_param_count; ++i) {
        const unsigned code = seq.m_params[i];
        if (code == 4u and seq.hasColonAfter(i)) {
            const std::size_t group_end = colon_group_end(seq, i);
            unsigned sub = 1u;
            if (i + 1u <= group_end) { sub = seq.m_params[i + 1u]; }
            if (sub == 0u) { style.m_flags &= ~TextStyleFlags::eUnderline; }
            else { style.m_flags |= TextStyleFlags::eUnderline; }
            i = group_end;
            continue;
        }
        if (code == 0u) { style = {}; continue; }
        if (code <= 9u) { style.m_flags |= k_sgr_set_flags[code]; continue; }
        if (code >= 20u and code <= 29u) { style.m_flags &= ~k_sgr_clear_flags[code - 20u]; continue; }
        if (code >= 30u and code <= 37u) { style.m_foreground = IndexedColor {static_cast<std::uint8_t>(code - 30u)}; continue; }
        if (code == 38u) { apply_extended_color(seq, i, style.m_foreground); continue; }
        if (code == 39u) { style.m_foreground = Color {}; continue; }
        if (code >= 40u and code <= 47u) { style.m_background = IndexedColor {static_cast<std::uint8_t>(code - 40u)}; continue; }
        if (code == 48u) { apply_extended_color(seq, i, style.m_background); continue; }
        if (code == 49u) { style.m_background = Color {}; continue; }
        if (code >= 90u and code <= 97u) { style.m_foreground = IndexedColor {static_cast<std::uint8_t>(8u + code - 90u)}; continue; }
        if (code >= 100u and code <= 107u) { style.m_background = IndexedColor {static_cast<std::uint8_t>(8u + code - 100u)}; }
    }
}

class ReplyRing
{
public:
    static StorageRequirements getStorageRequirements(std::size_t capacity_bytes) noexcept { return container_overhead(1u) + storage_requirements_of<char>(capacity_bytes); }
public:
    ReplyRing(std::pmr::memory_resource & resource, std::size_t capacity_bytes) : m_storage(capacity_bytes, '\0', std::addressof(resource)) {}
public:
    std::size_t push(std::string_view bytes) noexcept
    {
        const std::size_t cap = m_storage.size();
        const std::size_t n = std::min(bytes.size(), cap - m_size);
        if (n == 0u) { return 0u; }
        const std::size_t tail = (m_head + m_size) % cap;
        const std::size_t first = std::min(n, cap - tail);
        stdr::copy(bytes.substr(0u, first), m_storage.begin() + static_cast<std::ptrdiff_t>(tail));
        if (const std::size_t second = n - first; second > 0u) { stdr::copy(bytes.substr(first, second), m_storage.begin()); }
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
        stdr::copy(src.subspan(m_head, first), dest.begin());
        if (const std::size_t second = n - first; second > 0u) { stdr::copy(src.first(second), dest.subspan(first).begin()); }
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

} // namespace

struct VirtualTerminalImpl final : public VtSink
{
    static constexpr std::size_t k_wake_target_count = 3u;
    using reply_callback_t = VirtualTerminal::reply_callback_t;
public:
    VirtualTerminalImpl(std::pmr::memory_resource & resource, const VirtualTerminalOptions & options);
    VirtualTerminalImpl(const VirtualTerminalImpl &) = delete;
    VirtualTerminalImpl & operator=(const VirtualTerminalImpl &) = delete;
public:
    std::pmr::memory_resource & getMemoryResource() const noexcept { return m_resource; }
    void feed(std::string_view utf8_vt_bytes) noexcept;
    std::error_code resize(TerminalSize size) noexcept;
    void reset() noexcept;
    void clearScrollback() noexcept;
    void flushSynchronizedOutput() noexcept;
    void setWakeTarget(WakeTargetKind wake_target_kind, AnyWakeableRef wake_target) noexcept;
    void setReplyCallback(reply_callback_t callback) noexcept;
    std::size_t readReplies(std::span<char> dest) noexcept;
    EncodedInput encodeKey(KeyEvent event) const noexcept;
    std::error_code encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept;
    EncodedInput encodeMouse(MouseEvent event) const noexcept;
    EncodedInput encodeFocus(bool focused) const noexcept;
    std::uint64_t getRevision() const noexcept { return m_revision.load(std::memory_order_acquire); }
    TerminalSnapshot getSnapshot() const noexcept;
    ScreenBufferCapacity getScreenBufferCapacity() const noexcept;
    std::expected<bool, std::error_code> readScreen(ScreenBuffer & target, std::size_t scroll_offset) const noexcept;
public:
    void onPrint(char32_t codepoint) noexcept override;
    void onExecute(unsigned char control_byte) noexcept override;
    void onEsc(char intermediate, char final_byte) noexcept override;
    void onCsi(const CsiSequence & seq) noexcept override;
    void onOsc(std::string_view payload) noexcept override;
private:
    template <WakeTargetKind wake_target_kind>
    void notifyWakeTarget() const noexcept;
    void handlePrivateCsi(const CsiSequence & seq) noexcept;
    void handleDecPrivateMode(std::uint16_t mode, bool enabled) noexcept;
    void handleDecRequestMode(std::uint16_t mode) noexcept;
    void handleKittyKeyboardCsi(const CsiSequence & seq) noexcept;
    void handleDeviceStatusReport(std::uint16_t code) noexcept;
    void handleCursorStyle(std::uint16_t ps) noexcept;
    void queueOscColorReply(unsigned osc_code, Rgb rgb) noexcept;
    void queueReply(std::string_view bytes) noexcept;
    void deliverQueuedReplies() noexcept;
    TerminalModeFlags currentModesUnlocked() const noexcept;
    std::uint32_t activeKittyFlagsUnlocked() const noexcept;
private:
    std::uint64_t m_instance_id = 0;
    std::pmr::memory_resource & m_resource;
    mutable std::shared_mutex m_mutex {};
    mutable std::mutex m_callback_mutex {};
    ScreenGrid m_grid;
    VtParser m_parser {};
    ReplyRing m_reply_ring;
    std::pmr::string m_title;
    Rgb m_default_foreground {};
    Rgb m_default_background {};
    char32_t m_last_printed = U' ';
    MouseTrackingMode m_mouse_mode = MouseTrackingMode::eNone;
    bool m_app_cursor_keys = false;
    bool m_bracketed_paste = false;
    bool m_focus_reporting = false;
    bool m_sgr_mouse = false;
    bool m_sync_output = false;
    bool m_sync_dirty = false;
    std::size_t m_sync_bytes = 0;
    std::array<std::uint32_t, k_kitty_stack_depth> m_kitty_stack {};
    std::size_t m_kitty_depth = 0;
    std::uint64_t m_bell_count = 0;
    bool m_batch_bell = false;
    bool m_batch_reply = false;
    bool m_batch_mutated = false;
    std::atomic<std::uint64_t> m_revision {0};
    std::array<AnyWakeableRef, k_wake_target_count> m_wake_targets {};
    reply_callback_t m_reply_callback {};
    std::atomic<bool> m_has_reply_callback {false};
};

} // namespace lcf::vterm::details

namespace lcf::vterm {

namespace details {

void VirtualTerminalImplHandleTraits::close(VirtualTerminalImpl * impl_p) noexcept
{
    std::pmr::polymorphic_allocator<VirtualTerminalImpl> allocator {std::addressof(impl_p->getMemoryResource())};
    allocator.delete_object(impl_p);
}

} // namespace details

details::VirtualTerminalImpl & VirtualTerminal::getImpl() const noexcept
{
    assert(m_impl.isValid());
    return *m_impl;
}

void VirtualTerminal::feed(std::string_view utf8_vt_bytes) noexcept { this->getImpl().feed(utf8_vt_bytes); }
std::error_code VirtualTerminal::resize(TerminalSize size) noexcept { return this->getImpl().resize(size); }
void VirtualTerminal::reset() noexcept { this->getImpl().reset(); }
void VirtualTerminal::clearScrollback() noexcept { this->getImpl().clearScrollback(); }
void VirtualTerminal::flushSynchronizedOutput() noexcept { this->getImpl().flushSynchronizedOutput(); }
void VirtualTerminal::setWakeTarget(WakeTargetKind wake_target_kind, AnyWakeableRef wake_target) noexcept { this->getImpl().setWakeTarget(wake_target_kind, wake_target); }
void VirtualTerminal::setReplyCallback(reply_callback_t callback) noexcept { this->getImpl().setReplyCallback(std::move(callback)); }
std::size_t VirtualTerminal::readReplies(std::span<char> dest) noexcept { return this->getImpl().readReplies(dest); }
EncodedInput VirtualTerminal::encodeKey(KeyEvent event) const noexcept { return this->getImpl().encodeKey(event); }
std::error_code VirtualTerminal::encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept { return this->getImpl().encodePaste(utf8_text, out); }
EncodedInput VirtualTerminal::encodeMouse(MouseEvent event) const noexcept { return this->getImpl().encodeMouse(event); }
EncodedInput VirtualTerminal::encodeFocus(bool focused) const noexcept { return this->getImpl().encodeFocus(focused); }
std::uint64_t VirtualTerminal::getRevision() const noexcept { return this->getImpl().getRevision(); }
TerminalSnapshot VirtualTerminal::getSnapshot() const noexcept { return this->getImpl().getSnapshot(); }
ScreenBufferCapacity VirtualTerminal::getScreenBufferCapacity() const noexcept { return this->getImpl().getScreenBufferCapacity(); }
std::expected<bool, std::error_code> VirtualTerminal::readScreen(ScreenBuffer & target, std::size_t scroll_offset) const noexcept { return this->getImpl().readScreen(target, scroll_offset); }

std::expected<VirtualTerminal, std::error_code> make_virtual_terminal(const VirtualTerminalOptions & options) noexcept
{
    if (not details::has_valid_options(options)) { return std::unexpected(make_error_code(errc::invalid_argument)); }
    VirtualTerminal terminal;
    auto & resource = options.getMemoryResource();
    try {
        std::pmr::polymorphic_allocator<details::VirtualTerminalImpl> allocator {std::addressof(resource)};
        terminal.m_impl.reset(allocator.new_object<details::VirtualTerminalImpl>(resource, options));
    } catch (const std::exception &) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
    return terminal;
}

template <>
StorageRequirements storage_requirements_of<VirtualTerminal>(const VirtualTerminalOptions & options) noexcept
{
    if (not details::has_valid_options(options)) { return {}; }
    return storage_requirements_of<details::VirtualTerminalImpl>() +
        details::ScreenGrid::getStorageRequirements(options.getEffectiveMaxSize(), options.getMaxScrollbackLines(), options.getScrollbackCellCapacity()) +
        details::ReplyRing::getStorageRequirements(options.getReplyBufferBytes()) +
        details::container_overhead(1u) +
        storage_requirements_of<char>(config::k_default_title_max_bytes + details::k_title_storage_slack);
}

} // namespace lcf::vterm

namespace lcf::vterm::details {

VirtualTerminalImpl::VirtualTerminalImpl(std::pmr::memory_resource & resource, const VirtualTerminalOptions & options) :
    m_instance_id(g_next_vterm_id.fetch_add(1u, std::memory_order_relaxed)),
    m_resource(resource),
    m_grid(resource, options.getSize(), options.getEffectiveMaxSize(), options.getMaxScrollbackLines(), options.getScrollbackCellCapacity()),
    m_reply_ring(resource, options.getReplyBufferBytes()),
    m_title(std::addressof(resource)),
    m_default_foreground(options.getDefaultForeground()),
    m_default_background(options.getDefaultBackground()),
    m_wake_targets {
        options.getWakeTarget(WakeTargetKind::eScreen),
        options.getWakeTarget(WakeTargetKind::eReply),
        options.getWakeTarget(WakeTargetKind::eBell),
    }
{
    m_title.reserve(config::k_default_title_max_bytes);
}

void VirtualTerminalImpl::feed(std::string_view utf8_vt_bytes) noexcept
{
    if (utf8_vt_bytes.empty()) { return; }
    bool notify_screen = false;
    bool notify_reply = false;
    bool notify_bell = false;

    {
        std::scoped_lock lock {m_mutex};
        m_batch_bell = false;
        m_batch_reply = false;
        m_batch_mutated = false;

        m_parser.feed(utf8_vt_bytes, *this);

        if (m_sync_output) {
            m_sync_dirty = m_sync_dirty or m_batch_mutated;
            m_sync_bytes += utf8_vt_bytes.size();
            if (m_sync_bytes >= k_max_sync_bytes) {
                m_sync_output = false;
                m_sync_bytes = 0u;
            }
        }
        if (not m_sync_output and (m_batch_mutated or m_sync_dirty)) {
            m_sync_dirty = false;
            m_revision.fetch_add(1u, std::memory_order_acq_rel);
            notify_screen = true;
        }
        notify_reply = m_batch_reply;
        notify_bell = m_batch_bell;
    }

    if (notify_reply) {
        this->deliverQueuedReplies();
        this->notifyWakeTarget<WakeTargetKind::eReply>();
    }
    if (notify_screen) { this->notifyWakeTarget<WakeTargetKind::eScreen>(); }
    if (notify_bell) { this->notifyWakeTarget<WakeTargetKind::eBell>(); }
}

std::error_code VirtualTerminalImpl::resize(TerminalSize size) noexcept
{
    {
        std::scoped_lock lock {m_mutex};
        if (const std::error_code ec = m_grid.resize(size)) { return ec; }
        m_sync_output = false;
        m_sync_dirty = false;
        m_sync_bytes = 0u;
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
    }
    this->notifyWakeTarget<WakeTargetKind::eScreen>();
    return {};
}

void VirtualTerminalImpl::reset() noexcept
{
    {
        std::scoped_lock lock {m_mutex};
        m_grid.reset();
        m_parser.reset();
        m_reply_ring.clear();
        m_title.clear();
        m_last_printed = U' ';
        m_mouse_mode = MouseTrackingMode::eNone;
        m_app_cursor_keys = false;
        m_bracketed_paste = false;
        m_focus_reporting = false;
        m_sgr_mouse = false;
        m_sync_output = false;
        m_sync_dirty = false;
        m_sync_bytes = 0u;
        m_kitty_depth = 0u;
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
    }
    this->notifyWakeTarget<WakeTargetKind::eScreen>();
}

void VirtualTerminalImpl::clearScrollback() noexcept
{
    {
        std::scoped_lock lock {m_mutex};
        m_grid.clearScrollback();
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
    }
    this->notifyWakeTarget<WakeTargetKind::eScreen>();
}

void VirtualTerminalImpl::flushSynchronizedOutput() noexcept
{
    bool notify_screen = false;
    {
        std::scoped_lock lock {m_mutex};
        m_sync_output = false;
        m_sync_bytes = 0u;
        if (m_sync_dirty) {
            m_sync_dirty = false;
            m_revision.fetch_add(1u, std::memory_order_acq_rel);
            notify_screen = true;
        }
    }
    if (notify_screen) { this->notifyWakeTarget<WakeTargetKind::eScreen>(); }
}

void VirtualTerminalImpl::setWakeTarget(WakeTargetKind wake_target_kind, AnyWakeableRef wake_target) noexcept
{
    const std::size_t index = std::to_underlying(wake_target_kind);
    assert(index < m_wake_targets.size());
    std::scoped_lock lock {m_callback_mutex};
    m_wake_targets[index] = wake_target;
}

void VirtualTerminalImpl::setReplyCallback(reply_callback_t callback) noexcept
{
    const bool has_callback = static_cast<bool>(callback);
    {
        std::scoped_lock lock {m_callback_mutex};
        m_reply_callback.swap(callback);
    }
    m_has_reply_callback.store(has_callback, std::memory_order_release);
    if (has_callback) { this->deliverQueuedReplies(); }
}

std::size_t VirtualTerminalImpl::readReplies(std::span<char> dest) noexcept
{
    std::scoped_lock lock {m_mutex};
    return m_reply_ring.pop(dest);
}

EncodedInput VirtualTerminalImpl::encodeKey(KeyEvent event) const noexcept
{
    TerminalModeFlags modes = TerminalModeFlags::eNone;
    std::uint32_t kitty_flags = 0u;
    {
        std::shared_lock lock {m_mutex};
        modes = this->currentModesUnlocked();
        kitty_flags = this->activeKittyFlagsUnlocked();
    }
    return encode_key_input(event, modes, kitty_flags);
}

std::error_code VirtualTerminalImpl::encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept
{
    TerminalModeFlags modes = TerminalModeFlags::eNone;
    {
        std::shared_lock lock {m_mutex};
        modes = this->currentModesUnlocked();
    }
    return encode_paste_input(utf8_text, modes, out);
}

EncodedInput VirtualTerminalImpl::encodeMouse(MouseEvent event) const noexcept
{
    TerminalModeFlags modes = TerminalModeFlags::eNone;
    MouseTrackingMode mouse_mode = MouseTrackingMode::eNone;
    {
        std::shared_lock lock {m_mutex};
        modes = this->currentModesUnlocked();
        mouse_mode = m_mouse_mode;
    }
    return encode_mouse_input(event, modes, mouse_mode);
}

EncodedInput VirtualTerminalImpl::encodeFocus(bool focused) const noexcept
{
    TerminalModeFlags modes = TerminalModeFlags::eNone;
    {
        std::shared_lock lock {m_mutex};
        modes = this->currentModesUnlocked();
    }
    return encode_focus_input(focused, modes);
}

TerminalSnapshot VirtualTerminalImpl::getSnapshot() const noexcept
{
    std::shared_lock lock {m_mutex};
    return TerminalSnapshot {
        .m_revision = m_revision.load(std::memory_order_acquire),
        .m_size = m_grid.getSize(),
        .m_cursor = m_grid.getCursor(),
        .m_scrollback_count = m_grid.getScrollbackCount(),
        .m_pending_reply_bytes = m_reply_ring.size(),
        .m_bell_count = m_bell_count,
        .m_modes = this->currentModesUnlocked(),
        .m_mouse_mode = m_mouse_mode,
        .m_kitty_keyboard_flags = this->activeKittyFlagsUnlocked(),
    };
}

ScreenBufferCapacity VirtualTerminalImpl::getScreenBufferCapacity() const noexcept
{
    std::shared_lock lock {m_mutex};
    const TerminalSize max_size = m_grid.getMaxSize();
    return ScreenBufferCapacity {
        .m_max_cols = max_size.getCols(),
        .m_max_rows = max_size.getRows(),
        .m_max_title_bytes = config::k_default_title_max_bytes,
    };
}

std::expected<bool, std::error_code> VirtualTerminalImpl::readScreen(ScreenBuffer & target, std::size_t scroll_offset) const noexcept
{
    const std::uint64_t current_rev = this->getRevision();
    if (target.m_source_id == m_instance_id and target.m_revision == current_rev and target.m_scroll_offset == scroll_offset and not target.empty()) { return false; }

    std::shared_lock lock {m_mutex};
    const std::uint64_t locked_rev = m_revision.load(std::memory_order_acquire);
    const std::size_t clamped_offset = std::min(scroll_offset, m_grid.getScrollbackCount());
    if (target.m_source_id == m_instance_id and target.m_revision == locked_rev and target.m_scroll_offset == clamped_offset and not target.empty()) { return false; }

    try {
        std::size_t actual_offset = 0u;
        m_grid.copyViewport(clamped_offset, target.m_cells, target.m_row_wrapped, actual_offset);
        target.m_title.assign(m_title);
        target.m_size = m_grid.getSize();
        target.m_cursor = m_grid.getCursor();
        target.m_scrollback_count = m_grid.getScrollbackCount();
        target.m_scroll_offset = actual_offset;
        target.m_modes = this->currentModesUnlocked();
        target.m_mouse_mode = m_mouse_mode;
    } catch (...) {
        target.clear();
        return std::unexpected(make_error_code(errc::allocation_failed));
    }

    target.m_source_id = m_instance_id;
    target.m_revision = locked_rev;
    return true;
}

void VirtualTerminalImpl::onPrint(char32_t codepoint) noexcept
{
    if (m_grid.isDecGraphics()) { codepoint = translate_dec_special_graphics(codepoint); }
    const int width = codepoint_display_width(codepoint);
    if (width <= 0) { return; }
    m_grid.putCodepoint(codepoint, width);
    m_last_printed = codepoint;
    m_batch_mutated = true;
}

void VirtualTerminalImpl::onExecute(unsigned char control_byte) noexcept
{
    switch (control_byte) {
        case 0x07u: { ++m_bell_count; m_batch_bell = true; } break;
        case 0x08u: { m_grid.backspace(); m_batch_mutated = true; } break;
        case 0x09u: { m_grid.tab(); m_batch_mutated = true; } break;
        case 0x0Au:
        case 0x0Bu:
        case 0x0Cu: { m_grid.lineFeed(); m_batch_mutated = true; } break;
        case 0x0Du: { m_grid.carriageReturn(); m_batch_mutated = true; } break;
        case 0x0Eu: { m_grid.setDecGraphics(true); } break;
        case 0x0Fu: { m_grid.setDecGraphics(false); } break;
        default: break;
    }
}

void VirtualTerminalImpl::onEsc(char intermediate, char final_byte) noexcept
{
    if (intermediate == '(') {
        m_grid.setDecGraphics(final_byte == '0');
        return;
    }
    if (intermediate != '\0') { return; }
    switch (final_byte) {
        case '7': { m_grid.saveCursor(); } break;
        case '8': { m_grid.restoreCursor(); m_batch_mutated = true; } break;
        case 'D': { m_grid.lineFeed(); m_batch_mutated = true; } break;
        case 'E': { m_grid.carriageReturn(); m_grid.lineFeed(); m_batch_mutated = true; } break;
        case 'M': { m_grid.reverseIndex(); m_batch_mutated = true; } break;
        case 'c': { m_grid.reset(); m_title.clear(); m_batch_mutated = true; } break;
        default: break;
    }
}

void VirtualTerminalImpl::onCsi(const CsiSequence & seq) noexcept
{
    if (seq.m_prefix == '?') { this->handlePrivateCsi(seq); return; }
    if (seq.m_prefix == '>' or seq.m_prefix == '<') { this->handleKittyKeyboardCsi(seq); return; }
    if (seq.m_prefix != '\0') { return; }

    if (seq.m_intermediate == ' ' and seq.m_final == 'q') {
        this->handleCursorStyle(seq.rawParam(0u));
        return;
    }
    if (seq.m_intermediate != '\0') { return; }

    switch (seq.m_final) {
        case 'm': { apply_sgr_sequence(m_grid.activeStyle(), seq); } break;
        case 'A': { m_grid.moveCursorBy(-static_cast<int>(seq.param(0u, 1u)), 0); m_batch_mutated = true; } break;
        case 'B': { m_grid.moveCursorBy(static_cast<int>(seq.param(0u, 1u)), 0); m_batch_mutated = true; } break;
        case 'C': { m_grid.moveCursorBy(0, static_cast<int>(seq.param(0u, 1u))); m_batch_mutated = true; } break;
        case 'D': { m_grid.moveCursorBy(0, -static_cast<int>(seq.param(0u, 1u))); m_batch_mutated = true; } break;
        case 'E': { m_grid.carriageReturn(); m_grid.moveCursorBy(static_cast<int>(seq.param(0u, 1u)), 0); m_batch_mutated = true; } break;
        case 'F': { m_grid.carriageReturn(); m_grid.moveCursorBy(-static_cast<int>(seq.param(0u, 1u)), 0); m_batch_mutated = true; } break;
        case 'G':
        case '`': { m_grid.moveCursorTo(m_grid.getCursor().getRow(), static_cast<std::uint16_t>(seq.param(0u, 1u) - 1u), false); m_batch_mutated = true; } break;
        case 'd': { m_grid.moveCursorTo(static_cast<std::uint16_t>(seq.param(0u, 1u) - 1u), m_grid.getCursor().getCol(), true); m_batch_mutated = true; } break;
        case 'H':
        case 'f': {
            const auto row = static_cast<std::uint16_t>(seq.param(0u, 1u) - 1u);
            const auto col = static_cast<std::uint16_t>(seq.param(1u, 1u) - 1u);
            m_grid.moveCursorTo(row, col, true);
            m_batch_mutated = true;
        } break;
        case 'J': { m_grid.eraseDisplay(seq.rawParam(0u)); m_batch_mutated = true; } break;
        case 'K': { m_grid.eraseLine(seq.rawParam(0u)); m_batch_mutated = true; } break;
        case 'X': { m_grid.eraseChars(seq.param(0u, 1u)); m_batch_mutated = true; } break;
        case 'L': { m_grid.insertLines(seq.param(0u, 1u)); m_batch_mutated = true; } break;
        case 'M': { m_grid.deleteLines(seq.param(0u, 1u)); m_batch_mutated = true; } break;
        case '@': { m_grid.insertChars(seq.param(0u, 1u)); m_batch_mutated = true; } break;
        case 'P': { m_grid.deleteChars(seq.param(0u, 1u)); m_batch_mutated = true; } break;
        case 'S': { m_grid.scrollUp(seq.param(0u, 1u)); m_batch_mutated = true; } break;
        case 'T': { m_grid.scrollDown(seq.param(0u, 1u)); m_batch_mutated = true; } break;
        case 'r': {
            const auto top = static_cast<std::uint16_t>(seq.param(0u, 1u) - 1u);
            std::uint16_t bottom = seq.rawParam(1u);
            if (bottom > 0u) { --bottom; }
            m_grid.setScrollRegion(top, bottom);
            m_batch_mutated = true;
        } break;
        case 'b': {
            const std::uint16_t count = std::min<std::uint16_t>(seq.param(0u, 1u), m_grid.getSize().getCols());
            const int width = codepoint_display_width(m_last_printed);
            for (std::uint16_t i = 0u; i < count; ++i) { m_grid.putCodepoint(m_last_printed, width); }
            m_batch_mutated = true;
        } break;
        case 's': { m_grid.saveCursor(); } break;
        case 'u': { m_grid.restoreCursor(); m_batch_mutated = true; } break;
        case 'n': { this->handleDeviceStatusReport(seq.rawParam(0u)); } break;
        case 'c': { if (seq.rawParam(0u) == 0u) { this->queueReply("\x1B[?62;22c"); } } break;
        default: break;
    }
}

void VirtualTerminalImpl::onOsc(std::string_view payload) noexcept
{
    const std::size_t sep = payload.find(';');
    if (sep == std::string_view::npos) { return; }
    const std::string_view code = payload.substr(0u, sep);
    const std::string_view value = payload.substr(sep + 1u);

    if (code == "0" or code == "2") {
        const std::string_view clamped = value.substr(0u, config::k_default_title_max_bytes);
        try { m_title.assign(clamped); } catch (...) {}
        m_batch_mutated = true;
        return;
    }
    if (code == "10" and value == "?") { this->queueOscColorReply(10u, m_default_foreground); return; }
    if (code == "11" and value == "?") { this->queueOscColorReply(11u, m_default_background); }
}

void VirtualTerminalImpl::handlePrivateCsi(const CsiSequence & seq) noexcept
{
    if (seq.m_intermediate == '$' and seq.m_final == 'p') {
        this->handleDecRequestMode(seq.rawParam(0u));
        return;
    }
    if (seq.m_intermediate == '\0' and seq.m_final == 'u') {
        std::array<char, 24> buf {};
        this->queueReply(format_into(buf, "\x1B[?{}u", this->activeKittyFlagsUnlocked()));
        return;
    }
    if (seq.m_intermediate != '\0' or (seq.m_final != 'h' and seq.m_final != 'l')) { return; }
    const bool enabled = (seq.m_final == 'h');
    for (const std::uint16_t mode : seq.params()) { this->handleDecPrivateMode(mode, enabled); }
}

void VirtualTerminalImpl::handleDecPrivateMode(std::uint16_t mode, bool enabled) noexcept
{
    switch (mode) {
        case 1u: { m_app_cursor_keys = enabled; } break;
        case 6u: { m_grid.setOriginMode(enabled); m_batch_mutated = true; } break;
        case 7u: { m_grid.setAutoWrap(enabled); } break;
        case 25u: { m_grid.setCursorVisible(enabled); m_batch_mutated = true; } break;
        case 47u:
        case 1047u: {
            if (enabled) { m_grid.enterAlternateScreen(false); }
            else { m_grid.leaveAlternateScreen(false); }
            m_batch_mutated = true;
        } break;
        case 1049u: {
            if (enabled) { m_grid.enterAlternateScreen(true); }
            else { m_grid.leaveAlternateScreen(true); }
            m_batch_mutated = true;
        } break;
        case 9u: { assign_mouse_mode(m_mouse_mode, MouseTrackingMode::eX10, enabled); } break;
        case 1000u: { assign_mouse_mode(m_mouse_mode, MouseTrackingMode::eNormal, enabled); } break;
        case 1002u: { assign_mouse_mode(m_mouse_mode, MouseTrackingMode::eButtonEvent, enabled); } break;
        case 1003u: { assign_mouse_mode(m_mouse_mode, MouseTrackingMode::eAnyEvent, enabled); } break;
        case 1004u: { m_focus_reporting = enabled; } break;
        case 1006u: { m_sgr_mouse = enabled; } break;
        case 2004u: { m_bracketed_paste = enabled; } break;
        case 2026u: {
            m_sync_output = enabled;
            if (not enabled) { m_sync_bytes = 0u; }
        } break;
        default: break;
    }
}

void VirtualTerminalImpl::handleDecRequestMode(std::uint16_t mode) noexcept
{
    unsigned status = 0u;
    switch (mode) {
        case 1u: { status = decrqm_status(m_app_cursor_keys); } break;
        case 7u: { status = decrqm_status(m_grid.isAutoWrap()); } break;
        case 25u: { status = decrqm_status(m_grid.isCursorVisible()); } break;
        case 1004u: { status = decrqm_status(m_focus_reporting); } break;
        case 1006u: { status = decrqm_status(m_sgr_mouse); } break;
        case 1049u: { status = decrqm_status(m_grid.isAlternateScreen()); } break;
        case 2004u: { status = decrqm_status(m_bracketed_paste); } break;
        case 2026u: { status = decrqm_status(m_sync_output); } break;
        default: { status = 0u; } break;
    }
    std::array<char, 32> buf {};
    this->queueReply(format_into(buf, "\x1B[?{};{}$y", mode, status));
}

void VirtualTerminalImpl::handleKittyKeyboardCsi(const CsiSequence & seq) noexcept
{
    if (seq.m_prefix == '>' and seq.m_final == 'c') {
        this->queueReply("\x1B[>0;10;1c");
        return;
    }
    if (seq.m_final != 'u') { return; }
    if (seq.m_prefix == '>') {
        const std::uint32_t flags = seq.rawParam(0u);
        if (m_kitty_depth < m_kitty_stack.size()) { m_kitty_stack[m_kitty_depth++] = flags; }
        else { m_kitty_stack.back() = flags; }
        return;
    }
    if (seq.m_prefix == '<') {
        const std::size_t pop_count = std::min<std::size_t>(seq.param(0u, 1u), m_kitty_depth);
        m_kitty_depth -= pop_count;
    }
}

void VirtualTerminalImpl::handleDeviceStatusReport(std::uint16_t code) noexcept
{
    if (code == 5u) { this->queueReply("\x1B[0n"); return; }
    if (code != 6u) { return; }
    const CursorState cur = m_grid.getCursor();
    std::array<char, 32> buf {};
    this->queueReply(format_into(buf, "\x1B[{};{}R", static_cast<unsigned>(cur.getRow()) + 1u, static_cast<unsigned>(cur.getCol()) + 1u));
}

void VirtualTerminalImpl::handleCursorStyle(std::uint16_t ps) noexcept
{
    switch (ps) {
        case 0u:
        case 1u: { m_grid.setCursorStyle(CursorShape::eBlock, true); } break;
        case 2u: { m_grid.setCursorStyle(CursorShape::eBlock, false); } break;
        case 3u: { m_grid.setCursorStyle(CursorShape::eUnderline, true); } break;
        case 4u: { m_grid.setCursorStyle(CursorShape::eUnderline, false); } break;
        case 5u: { m_grid.setCursorStyle(CursorShape::eBar, true); } break;
        case 6u: { m_grid.setCursorStyle(CursorShape::eBar, false); } break;
        default: return;
    }
    m_batch_mutated = true;
}

void VirtualTerminalImpl::queueOscColorReply(unsigned osc_code, Rgb rgb) noexcept
{
    std::array<char, 48> buf {};
    const unsigned r = static_cast<unsigned>(rgb.getR()) * 257u;
    const unsigned g = static_cast<unsigned>(rgb.getG()) * 257u;
    const unsigned b = static_cast<unsigned>(rgb.getB()) * 257u;
    this->queueReply(format_into(buf, "\x1B]{};rgb:{:04x}/{:04x}/{:04x}\x1B\\", osc_code, r, g, b));
}

void VirtualTerminalImpl::queueReply(std::string_view bytes) noexcept
{
    if (bytes.empty()) { return; }
    if (m_reply_ring.push(bytes) > 0u) { m_batch_reply = true; }
}

void VirtualTerminalImpl::deliverQueuedReplies() noexcept
{
    if (not m_has_reply_callback.load(std::memory_order_acquire)) { return; }
    reply_callback_t callback {};
    try {
        std::scoped_lock lock {m_callback_mutex};
        callback = m_reply_callback;
    } catch (...) {
        return;
    }
    if (not callback) { return; }

    std::array<char, 512> chunk {};
    while (true) {
        std::size_t count = 0u;
        {
            std::scoped_lock lock {m_mutex};
            count = m_reply_ring.pop(chunk);
        }
        if (count == 0u) { break; }
        try { callback(std::string_view {chunk.data(), count}); } catch (...) {}
    }
}

TerminalModeFlags VirtualTerminalImpl::currentModesUnlocked() const noexcept
{
    TerminalModeFlags modes = TerminalModeFlags::eNone;
    if (m_app_cursor_keys) { modes |= TerminalModeFlags::eApplicationCursorKeys; }
    if (m_grid.isAutoWrap()) { modes |= TerminalModeFlags::eAutoWrap; }
    if (m_grid.isOriginMode()) { modes |= TerminalModeFlags::eOriginMode; }
    if (m_grid.isCursorVisible()) { modes |= TerminalModeFlags::eCursorVisible; }
    if (m_grid.isAlternateScreen()) { modes |= TerminalModeFlags::eAlternateScreen; }
    if (m_bracketed_paste) { modes |= TerminalModeFlags::eBracketedPaste; }
    if (m_focus_reporting) { modes |= TerminalModeFlags::eFocusReporting; }
    if (m_sgr_mouse) { modes |= TerminalModeFlags::eSgrMouse; }
    if (m_sync_output) { modes |= TerminalModeFlags::eSynchronizedOutput; }
    return modes;
}

std::uint32_t VirtualTerminalImpl::activeKittyFlagsUnlocked() const noexcept
{
    if (m_kitty_depth == 0u) { return 0u; }
    return m_kitty_stack[m_kitty_depth - 1u];
}

template <WakeTargetKind wake_target_kind>
void VirtualTerminalImpl::notifyWakeTarget() const noexcept
{
    AnyWakeableRef target {};
    {
        std::scoped_lock lock {m_callback_mutex};
        target = std::get<std::to_underlying(wake_target_kind)>(m_wake_targets);
    }
    target.wake();
}

} // namespace lcf::vterm::details
