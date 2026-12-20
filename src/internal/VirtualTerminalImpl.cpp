#include "internal/VirtualTerminalImpl.h"

#include "internal/input_encoder.h"
#include "internal/unicode_width.h"

#include <vterm/config/defaults.h>
#include <vterm/error.h>
#include <vterm/utils/enum_flags.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>

namespace lcf::vterm::details {

namespace {

constexpr std::size_t k_max_sync_bytes = 256u * 1024u;
constexpr ETerminalModeFlags k_default_modes = ETerminalModeFlags::AutoWrap | ETerminalModeFlags::CursorVisible;

std::atomic<std::uint64_t> g_next_vterm_id {1u};

template <std::size_t N, typename... Args>
std::string_view format_into(std::array<char, N> & buffer, std::format_string<Args...> format, Args &&... args) noexcept
{
    try {
        const auto format_result = std::format_to_n(buffer.begin(), std::ssize(buffer), format, std::forward<Args>(args)...);
        const auto length = static_cast<std::size_t>(std::min(format_result.size, std::ssize(buffer)));
        return {buffer.data(), length};
    } catch (...) {
        return {};
    }
}

constexpr std::array<ETextStyleFlags, 10> k_sgr_set_flags {{
    ETextStyleFlags::None,
    ETextStyleFlags::Bold,
    ETextStyleFlags::Dim,
    ETextStyleFlags::Italic,
    ETextStyleFlags::Underline,
    ETextStyleFlags::None,
    ETextStyleFlags::None,
    ETextStyleFlags::Inverse,
    ETextStyleFlags::Hidden,
    ETextStyleFlags::Strikethrough,
}};

constexpr std::array<ETextStyleFlags, 10> k_sgr_clear_flags {{
    ETextStyleFlags::None,
    ETextStyleFlags::None,
    ETextStyleFlags::Bold | ETextStyleFlags::Dim,
    ETextStyleFlags::Italic,
    ETextStyleFlags::Underline,
    ETextStyleFlags::None,
    ETextStyleFlags::None,
    ETextStyleFlags::Inverse,
    ETextStyleFlags::Hidden,
    ETextStyleFlags::Strikethrough,
}};

constexpr std::uint8_t clamp_channel(std::uint16_t value) noexcept
{ return static_cast<std::uint8_t>(std::min(value, std::uint16_t {255u})); }

std::size_t colon_group_end(const CsiSequence & seq, std::size_t start_index) noexcept
{
    std::size_t end = start_index;
    while (end + 1u < seq.m_param_count and seq.hasColonAfter(end)) { ++end; }
    return end;
}

constexpr bool assign_mouse_mode(EMouseTrackingMode & target, EMouseTrackingMode mode, bool enabled) noexcept
{
    const EMouseTrackingMode prev = target;
    if (enabled) { target = mode; }
    else if (target == mode) { target = EMouseTrackingMode::None; }
    return target != prev;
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
    const std::uint8_t red = clamp_channel(seq.m_params[index + 1u]);
    const std::uint8_t green = clamp_channel(seq.m_params[index + 2u]);
    const std::uint8_t blue = clamp_channel(seq.m_params[index + 3u]);
    if (colon_form) { index = group_end; }
    else { index += 3u; }
    target = Color {red, green, blue};
}

void apply_sgr_sequence(TextStyle & style, const CsiSequence & seq) noexcept
{
    if (seq.m_param_count == 0u) { style = {}; return; }
    for (std::size_t i = 0u; i < seq.m_param_count; ++i) {
        const unsigned code = seq.m_params[i];
        if (code == 4u and seq.hasColonAfter(i)) {
            const std::size_t group_end = colon_group_end(seq, i);
            unsigned subparam = 1u;
            if (i + 1u <= group_end) { subparam = seq.m_params[i + 1u]; }
            if (subparam == 0u) { style.m_flags &= ~ETextStyleFlags::Underline; }
            else { style.m_flags |= ETextStyleFlags::Underline; }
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

constexpr char ascii_to_lower(char ch) noexcept
{
    if (ch >= 'A' and ch <= 'Z') { return static_cast<char>(ch - 'A' + 'a'); }
    return ch;
}

constexpr bool is_ascii_alpha(char ch) noexcept
{
    return (ch >= 'a' and ch <= 'z') or (ch >= 'A' and ch <= 'Z');
}

constexpr int hex_digit_value(char ch) noexcept
{
    if (ch >= '0' and ch <= '9') { return ch - '0'; }
    if (ch >= 'a' and ch <= 'f') { return 10 + (ch - 'a'); }
    if (ch >= 'A' and ch <= 'F') { return 10 + (ch - 'A'); }
    return -1;
}

constexpr std::string_view k_file_scheme = "file://";

constexpr bool starts_with_file_scheme_icase(std::string_view value) noexcept
{
    if (value.size() < k_file_scheme.size()) { return false; }
    for (std::size_t i = 0u; i < k_file_scheme.size(); ++i) {
        if (ascii_to_lower(value[i]) != k_file_scheme[i]) { return false; }
    }
    return true;
}

std::optional<std::string_view> parse_osc7_working_directory(
    std::string_view value, std::array<char, config::k_default_working_directory_max_bytes> & output_buffer) noexcept
{
    if (not starts_with_file_scheme_icase(value)) { return std::nullopt; }
    const std::size_t slash_pos = value.find('/', k_file_scheme.size());
    if (slash_pos == std::string_view::npos) { return std::nullopt; }

    const std::string_view raw_path = value.substr(slash_pos);
    std::size_t output_length = 0u;
    for (std::size_t i = 0u; i < raw_path.size() and output_length < output_buffer.size(); ++i) {
        if (raw_path[i] == '%') {
            if (i + 2u >= raw_path.size()) { return std::nullopt; }
            const int high_nibble = hex_digit_value(raw_path[i + 1u]);
            const int low_nibble = hex_digit_value(raw_path[i + 2u]);
            if (high_nibble < 0 or low_nibble < 0) { return std::nullopt; }
            const char decoded = static_cast<char>((high_nibble << 4) | low_nibble);
            if (decoded == '\0') { return std::nullopt; }
            output_buffer[output_length++] = decoded;
            i += 2u;
            continue;
        }
        if (raw_path[i] == '\0') { return std::nullopt; }
        output_buffer[output_length++] = raw_path[i];
    }

    std::string_view result {output_buffer.data(), output_length};
    if (result.size() >= 3u
        and result[0] == '/'
        and is_ascii_alpha(result[1])
        and result[2] == ':'
        and (result.size() == 3u or result[3] == '/')) {
        result.remove_prefix(1u);
    }
    return result;
}

} // namespace

VirtualTerminalImpl::VirtualTerminalImpl(std::pmr::memory_resource & resource, const VirtualTerminalOptions & options) :
    m_instance_id(g_next_vterm_id.fetch_add(1u, std::memory_order_relaxed)),
    m_resource(resource),
    m_grid(
        resource,
        options.getSize(),
        options.getEffectiveMaxSize(),
        options.getMaxScrollbackLines(),
        options.getScrollbackCellCapacity(),
        options.shouldReserveMaxSize()),
    m_reply_ring(resource, options.getReplyBufferBytes()),
    m_title(std::addressof(resource)),
    m_working_directory(std::addressof(resource)),
    m_default_foreground(options.getDefaultForeground()),
    m_default_background(options.getDefaultBackground()),
    m_wake_targets {
        options.getWakeTarget(EWakeTargetKind::Screen),
        options.getWakeTarget(EWakeTargetKind::Reply),
        options.getWakeTarget(EWakeTargetKind::Bell),
    }
{
    m_title.reserve(config::k_default_title_max_bytes);
    m_working_directory.reserve(config::k_default_working_directory_max_bytes);
}

VirtualTerminalImpl::FeedWakeFlags VirtualTerminalImpl::feedUnlocked(std::string_view utf8_vt_bytes) noexcept
{
    FeedWakeFlags flags {};
    m_batch_bell = false;
    m_batch_reply = false;
    m_batch_mutated = false;

    m_parser.feed(utf8_vt_bytes, *this);

    if (utils::has_flags(m_modes, ETerminalModeFlags::SynchronizedOutput)) {
        m_sync_dirty = m_sync_dirty or m_batch_mutated;
        m_sync_bytes += utf8_vt_bytes.size();
        if (m_sync_bytes >= k_max_sync_bytes) {
            this->setModeFlagUnlocked(ETerminalModeFlags::SynchronizedOutput, false);
            m_sync_bytes = 0u;
        }
    }
    if (not utils::has_flags(m_modes, ETerminalModeFlags::SynchronizedOutput) and (m_batch_mutated or m_sync_dirty)) {
        m_sync_dirty = false;
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
        flags.m_screen = true;
    }
    flags.m_reply = m_batch_reply;
    flags.m_bell = m_batch_bell;
    return flags;
}

void VirtualTerminalImpl::feed(std::string_view utf8_vt_bytes) noexcept
{
    if (utf8_vt_bytes.empty()) { return; }
    FeedWakeFlags flags {};
    {
        std::scoped_lock lock {m_mutex};
        flags = this->feedUnlocked(utf8_vt_bytes);
    }
    if (flags.m_reply) { this->notifyWakeTarget<EWakeTargetKind::Reply>(); }
    if (flags.m_screen) { this->notifyWakeTarget<EWakeTargetKind::Screen>(); }
    if (flags.m_bell) { this->notifyWakeTarget<EWakeTargetKind::Bell>(); }
}

std::error_code VirtualTerminalImpl::resize(TerminalSize size) noexcept
{
    {
        std::scoped_lock lock {m_mutex};
        if (const std::error_code ec = m_grid.resize(size)) { return ec; }
        this->setModeFlagUnlocked(ETerminalModeFlags::SynchronizedOutput, false);
        m_sync_dirty = false;
        m_sync_bytes = 0u;
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
    }
    this->notifyWakeTarget<EWakeTargetKind::Screen>();
    return {};
}

std::error_code VirtualTerminalImpl::resizeAndFeed(TerminalSize size, std::string_view utf8_vt_bytes) noexcept
{
    FeedWakeFlags flags {};
    {
        std::scoped_lock lock {m_mutex};
        if (const std::error_code ec = m_grid.resize(size)) { return ec; }
        this->setModeFlagUnlocked(ETerminalModeFlags::SynchronizedOutput, false);
        m_sync_dirty = false;
        m_sync_bytes = 0u;
        if (not utf8_vt_bytes.empty()) { flags = this->feedUnlocked(utf8_vt_bytes); }
        if (not flags.m_screen) {
            m_revision.fetch_add(1u, std::memory_order_acq_rel);
            flags.m_screen = true;
        }
    }
    if (flags.m_reply) { this->notifyWakeTarget<EWakeTargetKind::Reply>(); }
    this->notifyWakeTarget<EWakeTargetKind::Screen>();
    if (flags.m_bell) { this->notifyWakeTarget<EWakeTargetKind::Bell>(); }
    return {};
}

void VirtualTerminalImpl::reset() noexcept
{
    {
        std::scoped_lock lock {m_mutex};
        this->resetStateUnlocked(true);
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
    }
    this->notifyWakeTarget<EWakeTargetKind::Screen>();
}

void VirtualTerminalImpl::clearScrollback() noexcept
{
    {
        std::scoped_lock lock {m_mutex};
        m_grid.clearScrollback();
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
    }
    this->notifyWakeTarget<EWakeTargetKind::Screen>();
}

void VirtualTerminalImpl::flushSynchronizedOutput() noexcept
{
    {
        std::scoped_lock lock {m_mutex};
        this->setModeFlagUnlocked(ETerminalModeFlags::SynchronizedOutput, false);
        m_sync_bytes = 0u;
        if (not m_sync_dirty) { return; }
        m_sync_dirty = false;
        m_revision.fetch_add(1u, std::memory_order_acq_rel);
    }
    this->notifyWakeTarget<EWakeTargetKind::Screen>();
}

void VirtualTerminalImpl::setWakeTarget(EWakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept
{
    const std::size_t index = std::to_underlying(wake_target_kind);
    if (index >= m_wake_targets.size()) { return; }
    std::scoped_lock lock {m_wake_mutex};
    m_wake_targets[index] = wake_target;
}

std::size_t VirtualTerminalImpl::readReplies(std::span<char> dest) noexcept
{
    std::scoped_lock lock {m_mutex};
    return m_reply_ring.pop(dest);
}

EncodedInput VirtualTerminalImpl::encodeKey(KeyEvent event) const noexcept
{
    ETerminalModeFlags modes = ETerminalModeFlags::None;
    std::uint32_t kitty_flags = 0u;
    {
        std::shared_lock lock {m_mutex};
        modes = m_modes;
        kitty_flags = this->activeKittyFlagsUnlocked();
    }
    return encode_key_input(event, modes, kitty_flags);
}

std::error_code VirtualTerminalImpl::encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept
{
    ETerminalModeFlags modes = ETerminalModeFlags::None;
    {
        std::shared_lock lock {m_mutex};
        modes = m_modes;
    }
    return encode_paste_input(utf8_text, modes, out);
}

EncodedInput VirtualTerminalImpl::encodeMouse(MouseEvent event) const noexcept
{
    ETerminalModeFlags modes = ETerminalModeFlags::None;
    EMouseTrackingMode mouse_mode = EMouseTrackingMode::None;
    {
        std::shared_lock lock {m_mutex};
        modes = m_modes;
        mouse_mode = m_mouse_mode;
    }
    return encode_mouse_input(event, modes, mouse_mode);
}

EncodedInput VirtualTerminalImpl::encodeFocus(bool focused) const noexcept
{
    ETerminalModeFlags modes = ETerminalModeFlags::None;
    {
        std::shared_lock lock {m_mutex};
        modes = m_modes;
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
        .m_modes = m_modes,
        .m_mouse_mode = m_mouse_mode,
        .m_kitty_keyboard_flags = this->activeKittyFlagsUnlocked(),
    };
}

std::string VirtualTerminalImpl::copyWorkingDirectory() const
{
    std::shared_lock lock {m_mutex};
    return std::string {m_working_directory};
}

ScreenBufferCapacity VirtualTerminalImpl::getScreenBufferCapacity() const noexcept
{
    std::shared_lock lock {m_mutex};
    const TerminalSize max_size = m_grid.getMaxSize();
    return ScreenBufferCapacity {
        .m_max_cols = max_size.getCols(),
        .m_max_rows = max_size.getRows(),
        .m_max_title_bytes = config::k_default_title_max_bytes,
        .m_max_working_directory_bytes = config::k_default_working_directory_max_bytes,
    };
}

std::expected<EReadStatus, std::error_code> VirtualTerminalImpl::readScreen(ScreenBuffer & target, std::size_t scroll_offset) const noexcept
{
    const std::uint64_t current_revision = m_revision.load(std::memory_order_acquire);
    if (target.m_source_id == m_instance_id and target.m_revision == current_revision and target.m_scroll_offset == scroll_offset) {
        return EReadStatus::Unchanged;
    }

    std::shared_lock lock {m_mutex};
    const std::uint64_t locked_revision = m_revision.load(std::memory_order_acquire);
    const std::size_t scrollback_count = m_grid.getScrollbackCount();
    const std::size_t clamped_offset = std::min(scroll_offset, scrollback_count);
    if (target.m_source_id == m_instance_id and target.m_revision == locked_revision and target.m_scroll_offset == clamped_offset) {
        return EReadStatus::Unchanged;
    }

    try {
        m_grid.copyViewport(clamped_offset, target.m_cells, target.m_row_wrapped);
        target.m_title.assign(m_title);
        target.m_working_directory.assign(m_working_directory);
        target.m_size = m_grid.getSize();
        target.m_cursor = m_grid.getCursor();
        target.m_scrollback_count = scrollback_count;
        target.m_scroll_offset = clamped_offset;
        target.m_modes = m_modes;
        target.m_mouse_mode = m_mouse_mode;
    } catch (...) {
        target.clear();
        return std::unexpected(make_error_code(errc::allocation_failed));
    }

    target.m_source_id = m_instance_id;
    target.m_revision = locked_revision;
    return EReadStatus::Updated;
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
        case '8': { m_grid.restoreCursor(); this->syncGridModesUnlocked(); m_batch_mutated = true; } break;
        case 'D': { m_grid.lineFeed(); m_batch_mutated = true; } break;
        case 'E': { m_grid.carriageReturn(); m_grid.lineFeed(); m_batch_mutated = true; } break;
        case 'M': { m_grid.reverseIndex(); m_batch_mutated = true; } break;
        case 'c': { this->resetStateUnlocked(false); m_batch_mutated = true; } break;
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
        case '`': {
            m_grid.moveCursorTo(m_grid.getCursor().getPosition().getRow(), static_cast<std::uint16_t>(seq.param(0u, 1u) - 1u), false);
            m_batch_mutated = true;
        } break;
        case 'd': {
            m_grid.moveCursorTo(static_cast<std::uint16_t>(seq.param(0u, 1u) - 1u), m_grid.getCursor().getPosition().getCol(), true);
            m_batch_mutated = true;
        } break;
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
            if (bottom == 0u) { bottom = m_grid.getSize().getRows(); }
            --bottom;
            m_grid.setScrollRegion(top, bottom);
            m_batch_mutated = true;
        } break;
        case 'b': {
            const std::uint16_t count = std::min(seq.param(0u, 1u), m_grid.getSize().getCols());
            const int width = codepoint_display_width(m_last_printed);
            for (std::uint16_t i = 0u; i < count; ++i) { m_grid.putCodepoint(m_last_printed, width); }
            m_batch_mutated = true;
        } break;
        case 's': { m_grid.saveCursor(); } break;
        case 'u': { m_grid.restoreCursor(); this->syncGridModesUnlocked(); m_batch_mutated = true; } break;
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
    if (code == "7") {
        std::array<char, config::k_default_working_directory_max_bytes> decoded_buffer {};
        const auto parsed = parse_osc7_working_directory(value, decoded_buffer);
        if (parsed.has_value() and *parsed != m_working_directory) {
            try {
                m_working_directory.assign(*parsed);
                m_batch_mutated = true;
            } catch (...) {}
        }
        return;
    }
    if (code == "9") {
        if (not value.starts_with("9;")) { return; }
        std::string_view cwd = value.substr(2u);
        if (cwd.size() >= 2u and cwd.front() == '"' and cwd.back() == '"') {
            cwd = cwd.substr(1u, cwd.size() - 2u);
        }
        cwd = cwd.substr(0u, config::k_default_working_directory_max_bytes);
        if (cwd.find('\0') != std::string_view::npos) { return; }
        if (cwd != m_working_directory) {
            try {
                m_working_directory.assign(cwd);
                m_batch_mutated = true;
            } catch (...) {}
        }
        return;
    }
    if (code == "10" and value == "?") { this->queueOscColorReply(10u, m_default_foreground); return; }
    if (code == "11" and value == "?") { this->queueOscColorReply(11u, m_default_background); }
}

void VirtualTerminalImpl::resetStateUnlocked(bool reset_parser) noexcept
{
    m_grid.reset();
    if (reset_parser) { m_parser.reset(); }
    m_reply_ring.clear();
    m_title.clear();
    m_working_directory.clear();
    m_last_printed = U' ';
    m_modes = k_default_modes;
    m_mouse_mode = EMouseTrackingMode::None;
    m_sync_dirty = false;
    m_sync_bytes = 0u;
    m_kitty_stack = {};
    m_kitty_depth = 0u;
    m_batch_reply = false;
}

bool VirtualTerminalImpl::setModeFlagUnlocked(ETerminalModeFlags flag, bool enabled) noexcept
{
    const ETerminalModeFlags prev = m_modes;
    if (enabled) { m_modes |= flag; }
    else { m_modes &= ~flag; }
    return m_modes != prev;
}

void VirtualTerminalImpl::syncGridModesUnlocked() noexcept
{
    this->setModeFlagUnlocked(ETerminalModeFlags::AutoWrap, m_grid.isAutoWrap());
    this->setModeFlagUnlocked(ETerminalModeFlags::OriginMode, m_grid.isOriginMode());
    this->setModeFlagUnlocked(ETerminalModeFlags::CursorVisible, m_grid.isCursorVisible());
    this->setModeFlagUnlocked(ETerminalModeFlags::AlternateScreen, m_grid.isAlternateScreen());
}

void VirtualTerminalImpl::handlePrivateCsi(const CsiSequence & seq) noexcept
{
    if (seq.m_intermediate == '$' and seq.m_final == 'p') {
        this->handleDecRequestMode(seq.rawParam(0u));
        return;
    }
    if (seq.m_intermediate == '\0' and seq.m_final == 'u') {
        std::array<char, 24> reply_buffer {};
        this->queueReply(format_into(reply_buffer, "\x1B[?{}u", this->activeKittyFlagsUnlocked()));
        return;
    }
    if (seq.m_intermediate != '\0' or (seq.m_final != 'h' and seq.m_final != 'l')) { return; }
    const bool enabled = (seq.m_final == 'h');
    for (const std::uint16_t mode : seq.params()) { this->handleDecPrivateMode(mode, enabled); }
}

void VirtualTerminalImpl::handleDecPrivateMode(std::uint16_t mode, bool enabled) noexcept
{
    switch (mode) {
        case 1u: {
            if (this->setModeFlagUnlocked(ETerminalModeFlags::ApplicationCursorKeys, enabled)) { m_batch_mutated = true; }
        } break;
        case 6u: {
            m_grid.setOriginMode(enabled);
            this->setModeFlagUnlocked(ETerminalModeFlags::OriginMode, enabled);
            m_batch_mutated = true;
        } break;
        case 7u: {
            m_grid.setAutoWrap(enabled);
            if (this->setModeFlagUnlocked(ETerminalModeFlags::AutoWrap, enabled)) { m_batch_mutated = true; }
        } break;
        case 25u: {
            m_grid.setCursorVisible(enabled);
            if (this->setModeFlagUnlocked(ETerminalModeFlags::CursorVisible, enabled)) { m_batch_mutated = true; }
        } break;
        case 47u:
        case 1047u: {
            if (enabled) {
                if (m_grid.enterAlternateScreen(false)) {
                    this->setModeFlagUnlocked(ETerminalModeFlags::AlternateScreen, true);
                    m_batch_mutated = true;
                }
            } else {
                m_grid.leaveAlternateScreen(false);
                this->setModeFlagUnlocked(ETerminalModeFlags::AlternateScreen, false);
                m_batch_mutated = true;
            }
        } break;
        case 1049u: {
            if (enabled) {
                if (m_grid.enterAlternateScreen(true)) {
                    this->syncGridModesUnlocked();
                    m_batch_mutated = true;
                }
            } else {
                m_grid.leaveAlternateScreen(true);
                this->syncGridModesUnlocked();
                m_batch_mutated = true;
            }
        } break;
        case 9u: { if (assign_mouse_mode(m_mouse_mode, EMouseTrackingMode::X10, enabled)) { m_batch_mutated = true; } } break;
        case 1000u: { if (assign_mouse_mode(m_mouse_mode, EMouseTrackingMode::Normal, enabled)) { m_batch_mutated = true; } } break;
        case 1002u: { if (assign_mouse_mode(m_mouse_mode, EMouseTrackingMode::ButtonEvent, enabled)) { m_batch_mutated = true; } } break;
        case 1003u: { if (assign_mouse_mode(m_mouse_mode, EMouseTrackingMode::AnyEvent, enabled)) { m_batch_mutated = true; } } break;
        case 1004u: {
            if (this->setModeFlagUnlocked(ETerminalModeFlags::FocusReporting, enabled)) { m_batch_mutated = true; }
        } break;
        case 1006u: {
            if (this->setModeFlagUnlocked(ETerminalModeFlags::SgrMouse, enabled)) { m_batch_mutated = true; }
        } break;
        case 2004u: {
            if (this->setModeFlagUnlocked(ETerminalModeFlags::BracketedPaste, enabled)) { m_batch_mutated = true; }
        } break;
        case 2026u: {
            this->setModeFlagUnlocked(ETerminalModeFlags::SynchronizedOutput, enabled);
            if (not enabled) { m_sync_bytes = 0u; }
        } break;
        default: break;
    }
}

void VirtualTerminalImpl::handleDecRequestMode(std::uint16_t mode) noexcept
{
    unsigned status = 0u;
    switch (mode) {
        case 1u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::ApplicationCursorKeys)); } break;
        case 6u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::OriginMode)); } break;
        case 7u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::AutoWrap)); } break;
        case 9u: { status = decrqm_status(m_mouse_mode == EMouseTrackingMode::X10); } break;
        case 25u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::CursorVisible)); } break;
        case 47u:
        case 1047u:
        case 1049u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::AlternateScreen)); } break;
        case 1000u: { status = decrqm_status(m_mouse_mode == EMouseTrackingMode::Normal); } break;
        case 1002u: { status = decrqm_status(m_mouse_mode == EMouseTrackingMode::ButtonEvent); } break;
        case 1003u: { status = decrqm_status(m_mouse_mode == EMouseTrackingMode::AnyEvent); } break;
        case 1004u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::FocusReporting)); } break;
        case 1006u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::SgrMouse)); } break;
        case 2004u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::BracketedPaste)); } break;
        case 2026u: { status = decrqm_status(utils::has_flags(m_modes, ETerminalModeFlags::SynchronizedOutput)); } break;
        default: break;
    }
    std::array<char, 32> reply_buffer {};
    this->queueReply(format_into(reply_buffer, "\x1B[?{};{}$y", mode, status));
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
    const std::size_t pop_count = std::min<std::size_t>(seq.param(0u, 1u), m_kitty_depth);
    m_kitty_depth -= pop_count;
}

void VirtualTerminalImpl::handleDeviceStatusReport(std::uint16_t code) noexcept
{
    if (code == 5u) { this->queueReply("\x1B[0n"); return; }
    if (code != 6u) { return; }
    const GridPosition position = m_grid.getCursor().getPosition();
    std::array<char, 32> reply_buffer {};
    this->queueReply(format_into(reply_buffer, "\x1B[{};{}R", position.getRow() + 1u, position.getCol() + 1u));
}

void VirtualTerminalImpl::handleCursorStyle(std::uint16_t style_code) noexcept
{
    switch (style_code) {
        case 0u:
        case 1u: { m_grid.setCursorStyle(ECursorShape::Block, true); } break;
        case 2u: { m_grid.setCursorStyle(ECursorShape::Block, false); } break;
        case 3u: { m_grid.setCursorStyle(ECursorShape::Underline, true); } break;
        case 4u: { m_grid.setCursorStyle(ECursorShape::Underline, false); } break;
        case 5u: { m_grid.setCursorStyle(ECursorShape::Bar, true); } break;
        case 6u: { m_grid.setCursorStyle(ECursorShape::Bar, false); } break;
        default: return;
    }
    m_batch_mutated = true;
}

void VirtualTerminalImpl::queueOscColorReply(unsigned osc_code, Rgb rgb) noexcept
{
    std::array<char, 48> reply_buffer {};
    const unsigned red = rgb.getR() * 257u;
    const unsigned green = rgb.getG() * 257u;
    const unsigned blue = rgb.getB() * 257u;
    this->queueReply(format_into(reply_buffer, "\x1B]{};rgb:{:04x}/{:04x}/{:04x}\x1B\\", osc_code, red, green, blue));
}

void VirtualTerminalImpl::queueReply(std::string_view bytes) noexcept
{
    if (m_reply_ring.push(bytes) > 0u) { m_batch_reply = true; }
}

std::uint32_t VirtualTerminalImpl::activeKittyFlagsUnlocked() const noexcept
{
    if (m_kitty_depth == 0u) { return 0u; }
    return m_kitty_stack[m_kitty_depth - 1u];
}

template <EWakeTargetKind wake_target_kind>
void VirtualTerminalImpl::notifyWakeTarget() const noexcept
{
    static_assert(std::to_underlying(wake_target_kind) < k_wake_target_count);
    utils::AnyWakeableRef target {};
    {
        std::scoped_lock lock {m_wake_mutex};
        target = std::get<std::to_underlying(wake_target_kind)>(m_wake_targets);
    }
    target.wake();
}

} // namespace lcf::vterm::details
