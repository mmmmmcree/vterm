#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
    #include <vterm/error.h>
    #include <vterm/utils/color.h>
    #include <vterm/utils/handle.h>
    #include <vterm/utils/storage.h>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <limits>
#include <memory_resource>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#if LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

namespace vt = lcf::vterm;

namespace {

struct AtomicWakeTarget
{
    void wake() noexcept { m_count.fetch_add(1u, std::memory_order_relaxed); }
    std::size_t count() const noexcept { return m_count.load(std::memory_order_relaxed); }
    std::atomic<std::size_t> m_count {0u};
};

struct NonNoexceptHandleTraits
{
    static constexpr int invalid() noexcept { return -1; }
    static void destroy(int) {}
};

enum class ECustomFlags : std::uint8_t { None = 0u, A = 0x1u << 0, B = 0x1u << 1 };

struct CountingHandleTraits
{
    int * m_destroyed_count_p = nullptr;
    static constexpr int invalid() noexcept { return -1; }
    void destroy(int handle) noexcept { if (m_destroyed_count_p != nullptr and handle >= 0) { ++(*m_destroyed_count_p); } }
};

struct RefCountedNode
{
    void retain() noexcept { ++m_refs; }
    void release() noexcept { if (--m_refs == 0 and m_destroyed_p != nullptr) { *m_destroyed_p = true; } }
    int m_refs = 1;
    bool * m_destroyed_p = nullptr;
};

} // namespace

template <>
inline constexpr bool lcf::vterm::utils::is_enum_flags_v<ECustomFlags> = true;

namespace {

static_assert(vt::wakeable_c<AtomicWakeTarget>);
static_assert(vt::utils::enum_flags_c<vt::ETextStyleFlags> and vt::utils::enum_flags_c<vt::ETerminalModeFlags>);
static_assert(vt::utils::enum_flags_c<vt::EKeyModifierFlags> and vt::vterm_enum_flags_c<vt::EKeyModifierFlags>);
static_assert(not vt::utils::enum_flags_c<vt::ECellWidthKind>);
#if !LCF_TEST_USE_MODULES
static_assert(sizeof(vt::utils::UniqueHandle<vt::details::VirtualTerminalImpl *>) == sizeof(void *));
static_assert(vt::utils::unique_handle_traits_c<vt::details::VirtualTerminalImpl *, vt::utils::unique_handle_traits<vt::details::VirtualTerminalImpl *>>);
#endif
static_assert(sizeof(vt::VirtualTerminal) == sizeof(void *));
static_assert(vt::utils::unique_handle_traits_c<int, CountingHandleTraits>);
static_assert(not vt::utils::unique_handle_traits_c<int, NonNoexceptHandleTraits>);
static_assert(vt::utils::shared_handle_traits_c<RefCountedNode *, vt::utils::shared_handle_traits<RefCountedNode *>>);
static_assert(std::same_as<decltype(std::declval<vt::Color>().getIndex()), std::optional<vt::IndexedColor>>);
static_assert(vt::TerminalSize {}.isEmpty() and vt::TerminalSize {}.getCols() == 0u and vt::TerminalSize {}.getRows() == 0u);
static_assert(std::same_as<decltype(std::declval<vt::CursorState>().getPosition()), vt::GridPosition>);
static_assert(std::same_as<decltype(std::declval<vt::MouseEvent>().getPosition()), vt::GridPosition>);
static_assert(std::same_as<decltype(std::declval<vt::Cell>().getWidthKind()), vt::ECellWidthKind>);
static_assert(sizeof(vt::Color) == 4u and alignof(vt::Color) == 1u and sizeof(vt::Cell) == 12u and alignof(vt::Cell) == 4u);
static_assert(std::is_trivially_copyable_v<vt::Color> and std::is_trivially_copyable_v<vt::TextStyle> and std::is_trivially_copyable_v<vt::Cell>);

constexpr bool test_color_and_cell_roundtrip() noexcept
{
    constexpr vt::Color def {}, idx {vt::IndexedColor {196u}}, rgb {12u, 34u, 56u}, rgb_struct {vt::Rgb {12u, 34u, 56u}};
    constexpr vt::Rgb expected_rgb {12u, 34u, 56u};
    if (def.getKind() != vt::EColorKind::Default or not def.isDefault() or def.isIndexed() or def.isRgb()) { return false; }
    if (def.getIndex().has_value() or def.getRgb().has_value() or not std::holds_alternative<std::monostate>(def.getValue())) { return false; }
    if (vt::Color {vt::Color::value_t {std::monostate {}}} != def) { return false; }
    if (def == vt::Color {vt::IndexedColor {0u}} or def == vt::Color {0u, 0u, 0u}) { return false; }
    if (idx.getKind() != vt::EColorKind::Indexed or idx.isDefault() or not idx.isIndexed() or idx.isRgb()) { return false; }
    if (idx.getIndex() != vt::IndexedColor {196u} or idx.getRgb().has_value()) { return false; }
    if (not std::holds_alternative<vt::IndexedColor>(idx.getValue()) or std::get<vt::IndexedColor>(idx.getValue()) != vt::IndexedColor {196u}) { return false; }
    if (vt::Color {vt::Color::value_t {vt::IndexedColor {196u}}} != idx or idx == def) { return false; }
    if (rgb != rgb_struct or rgb.getKind() != vt::EColorKind::Rgb or rgb.isDefault() or rgb.isIndexed() or not rgb.isRgb()) { return false; }
    if (rgb.getIndex().has_value() or rgb.getRgb() != expected_rgb) { return false; }
    if (not std::holds_alternative<vt::Rgb>(rgb.getValue()) or std::get<vt::Rgb>(rgb.getValue()) != expected_rgb) { return false; }
    if (vt::Color {vt::Color::value_t {expected_rgb}} != rgb or rgb == idx) { return false; }
    constexpr vt::Cell blank {};
    if (not blank.isBlank() or blank.getCodepoint() != U' ' or blank.getWidthKind() != vt::ECellWidthKind::Normal) { return false; }
    if (blank.getStyle() != vt::TextStyle {}) { return false; }
    constexpr vt::ETextStyleFlags all_flags =
        vt::ETextStyleFlags::Bold | vt::ETextStyleFlags::Dim | vt::ETextStyleFlags::Italic |
        vt::ETextStyleFlags::Underline | vt::ETextStyleFlags::Inverse | vt::ETextStyleFlags::Hidden | vt::ETextStyleFlags::Strikethrough;
    constexpr vt::TextStyle styled {idx, rgb, all_flags};
    constexpr vt::Cell packed {U'\U0010FFFF', styled, vt::ECellWidthKind::WideLead};
    if (packed.getCodepoint() != U'\U0010FFFF' or packed.getStyle() != styled) { return false; }
    if (not packed.isWideLead() or packed.isWideTrail() or packed.isBlank()) { return false; }
    constexpr vt::Cell masked {static_cast<char32_t>(0xFF000041u), vt::TextStyle {}, vt::ECellWidthKind::WideTrail};
    return masked.getCodepoint() == U'A' and masked.isWideTrail();
}

static_assert(test_color_and_cell_roundtrip());

struct CountingMemoryResource final : std::pmr::memory_resource
{
    std::size_t countSize(std::size_t bytes) const noexcept { return static_cast<std::size_t>(std::ranges::count(m_alloc_sizes, bytes)); }
    void failAfter(std::size_t offset) noexcept { m_fail_on_alloc_index = m_alloc_calls + offset; }
    void clearFailure() noexcept { m_fail_on_alloc_index = std::numeric_limits<std::size_t>::max(); }
    void * do_allocate(std::size_t bytes, std::size_t alignment) override
    {
        if (m_alloc_calls == m_fail_on_alloc_index) { throw std::bad_alloc {}; }
        void * ptr = std::pmr::get_default_resource()->allocate(bytes, alignment);
        ++m_alloc_calls; m_live_bytes += bytes; m_total_bytes += bytes; m_alloc_sizes.push_back(bytes);
        return ptr;
    }
    void do_deallocate(void * ptr, std::size_t bytes, std::size_t alignment) override
    {
        ++m_dealloc_calls; m_live_bytes -= bytes;
        std::pmr::get_default_resource()->deallocate(ptr, bytes, alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource & other) const noexcept override { return this == &other; }

    std::size_t m_alloc_calls = 0, m_dealloc_calls = 0, m_live_bytes = 0, m_total_bytes = 0;
    std::size_t m_fail_on_alloc_index = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> m_alloc_sizes {};
};

vt::VirtualTerminal make_term(const vt::VirtualTerminalOptions & options)
{
    auto expected = vt::make_virtual_terminal(options);
    if (not expected.has_value()) { ADD_FAILURE() << expected.error().message(); return {}; }
    return std::move(*expected);
}
vt::VirtualTerminal make_term(vt::TerminalSize size) { return make_term(vt::VirtualTerminalOptions {}.setSize(size)); }

void read_updated(const vt::VirtualTerminal & term, vt::ScreenBuffer & screen, std::size_t offset = 0u)
{
    const auto status = term.readScreen(screen, offset);
    ASSERT_TRUE(status.has_value()) << status.error().message();
    EXPECT_EQ(*status, vt::EReadStatus::Updated);
}
vt::ScreenBuffer read_screen(const vt::VirtualTerminal & term, std::size_t offset = 0u) { vt::ScreenBuffer s; read_updated(term, s, offset); return s; }

std::string row_text(const vt::ScreenBuffer & screen, std::uint16_t row)
{
    if (screen.getCols() == 0u) { return {}; }
    std::pmr::string out;
    (void)screen.extractText({row, 0u}, {row, static_cast<std::uint16_t>(screen.getCols() - 1u)}, out);
    while (not out.empty() and out.back() == ' ') { out.pop_back(); }
    return std::string {out};
}

std::string drain_replies(vt::VirtualTerminal & term)
{
    std::string out;
    std::array<char, 64> chunk {};
    while (const std::size_t n = term.readReplies(chunk)) { out.append(chunk.data(), n); }
    return out;
}

} // namespace

TEST(VirtualTerminalApi, OptionsValidationStorageAndPmrBudget)
{
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({0u, 24u})).has_value());
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({80u, 0u})).has_value());
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setReplyBufferBytes(0u)).has_value());
    EXPECT_STREQ(vt::error_category().name(), "lcf.vterm");
    EXPECT_EQ(vt::make_error_code(vt::errc::invalid_argument).category(), vt::error_category());

    vt::VirtualTerminalOptions options;
    options.setSize({40u, 12u}).setMaxSize({80u, 24u}).setMaxScrollbackLines(64u).setScrollbackCellCapacity(2048u).setReplyBufferBytes(512u);
    const vt::StorageRequirements vt_req = vt::utils::storage_requirements_of<vt::VirtualTerminal>(options);
    const vt::StorageRequirements sb_req = vt::utils::storage_requirements_of<vt::ScreenBuffer>(options.getScreenBufferCapacity());
    EXPECT_EQ(vt_req, vt::utils::storage_requirements_of<const vt::VirtualTerminal>(options));
    EXPECT_EQ(sb_req, vt::utils::storage_requirements_of<const vt::ScreenBuffer>(options.getScreenBufferCapacity()));
    ASSERT_FALSE(vt_req.isEmpty()); ASSERT_FALSE(sb_req.isEmpty());

    const vt::StorageRequirements total = vt_req + sb_req + vt::utils::storage_requirements_of<char>(2048u);
    std::vector<std::byte> storage(total.getSizeBytes() + total.getAlignment() * 4u);
    std::pmr::monotonic_buffer_resource arena {storage.data(), storage.size(), std::pmr::null_memory_resource()};
    options.setMemoryResource(arena);
    EXPECT_EQ(&options.getMemoryResource(), &arena);
    vt::VirtualTerminalOptions cleared = options;
    cleared.clearMemoryResource();
    EXPECT_EQ(&cleared.getMemoryResource(), std::pmr::get_default_resource());

    vt::VirtualTerminal term = make_term(options);
    vt::ScreenBuffer screen {arena};
    EXPECT_TRUE(screen.isEmpty());
    ASSERT_EQ(screen.reserve(term.getScreenBufferCapacity()), std::error_code {});

    term.feed("\x1B]2;PMR\x07\x1B]7;file:///tmp/pmr%20dir\x07\x1B[?2004hPMR_OK\x1B[6n\x1B[?2026$p\x1B]10;?\x07\x1B]11;?\x07\r\n");
    for (int i = 0; i < 20; ++i) { term.feed("SB\r\n"); }
    EXPECT_GT(term.getSnapshot().getScrollbackCount(), 0u);
    term.feed("\x1B[?1049hALT\x1B[?1049l\x1B]9;9;\"/var/pmr\"\x1B\\");
    ASSERT_EQ(term.resize({80u, 24u}), std::error_code {});
    read_updated(term, screen);
    EXPECT_FALSE(screen.isEmpty()); EXPECT_EQ(screen.getWorkingDirectory(), "/var/pmr");

    std::pmr::string extracted {&arena}, pasted {&arena};
    extracted.reserve(256u); pasted.reserve(256u);
    ASSERT_EQ(screen.extractText({0u, 0u}, {0u, 5u}, extracted), std::error_code {});
    EXPECT_EQ(extracted, "PMR_OK");
    ASSERT_EQ(term.encodePaste("hello\r\nworld", pasted), std::error_code {});
    EXPECT_EQ(pasted, "\x1B[200~hello\nworld\x1B[201~");
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Enter, 0u, vt::EKeyModifierFlags::Shift}).view(), "\x1B[13;2u");
    EXPECT_EQ(term.readScreen(screen).value_or(vt::EReadStatus::Updated), vt::EReadStatus::Unchanged);

    constexpr std::size_t k_max = std::numeric_limits<std::size_t>::max();
    EXPECT_EQ((vt::StorageRequirements {k_max - 4u, 8u} + vt::StorageRequirements {16u, 8u}).getSizeBytes(), k_max);
    const vt::ScreenBufferCapacity huge_title {.m_max_cols = 4u, .m_max_rows = 4u, .m_max_title_bytes = k_max};
    const vt::ScreenBufferCapacity huge_cwd {.m_max_cols = 4u, .m_max_rows = 4u, .m_max_working_directory_bytes = k_max};
    EXPECT_EQ(vt::utils::storage_requirements_of<vt::ScreenBuffer>(huge_title).getSizeBytes(), k_max);
    EXPECT_EQ(vt::utils::storage_requirements_of<vt::ScreenBuffer>(huge_cwd).getSizeBytes(), k_max);
}

TEST(VirtualTerminalApi, DefaultAndMovedFromTerminalAreNullSafe)
{
    vt::VirtualTerminal default_term, moved_from = make_term({20u, 6u});
    vt::VirtualTerminal owner = std::move(moved_from);
    EXPECT_FALSE(static_cast<bool>(default_term)); EXPECT_TRUE(static_cast<bool>(owner)); EXPECT_FALSE(static_cast<bool>(moved_from));

    const std::error_code invalid = vt::make_error_code(vt::errc::invalid_argument);
    for (vt::VirtualTerminal * term_p : {&default_term, &moved_from}) {
        AtomicWakeTarget wake {};
        std::array<char, 16> buf {};
        std::pmr::string paste {"stale"};
        vt::ScreenBuffer screen;
        term_p->feed("\x1B[2Jhello\x1B[6n");
        EXPECT_EQ(term_p->resize({10u, 5u}), invalid); EXPECT_EQ(term_p->resizeAndFeed({10u, 5u}, "x"), invalid);
        term_p->reset(); term_p->clearScrollback(); term_p->flushSynchronizedOutput();
        term_p->setWakeTarget(vt::EWakeTargetKind::Screen, wake);
        EXPECT_EQ(term_p->readReplies(buf), 0u);
        EXPECT_TRUE(term_p->encodeKey({vt::EKeyCode::Enter, 0u, vt::EKeyModifierFlags::None}).isEmpty());
        EXPECT_EQ(term_p->encodePaste("abc", paste), invalid); EXPECT_TRUE(paste.empty());
        EXPECT_TRUE(term_p->encodeMouse({vt::EMouseEventKind::Press, vt::EMouseButton::Left, {0u, 0u}, vt::EKeyModifierFlags::None}).isEmpty());
        EXPECT_TRUE(term_p->encodeFocus(true).isEmpty());
        EXPECT_EQ(term_p->getSnapshot(), vt::TerminalSnapshot {}); EXPECT_TRUE(term_p->copyWorkingDirectory().empty());
        EXPECT_EQ(term_p->getScreenBufferCapacity(), vt::ScreenBufferCapacity {});
        const auto read_res = term_p->readScreen(screen);
        ASSERT_FALSE(read_res.has_value()); EXPECT_EQ(read_res.error(), invalid); EXPECT_EQ(wake.count(), 0u);
    }
}

TEST(VirtualTerminalApi, ScreenBufferMoveBoundsExtractAndClear)
{
    std::array<std::byte, 64 * 1024> storage_a {}, storage_b {};
    std::pmr::monotonic_buffer_resource arena_a {storage_a.data(), storage_a.size(), std::pmr::null_memory_resource()};
    std::pmr::monotonic_buffer_resource arena_b {storage_b.data(), storage_b.size(), std::pmr::null_memory_resource()};
    vt::VirtualTerminal term = make_term(vt::VirtualTerminalOptions {}.setSize({20u, 4u}).setMaxSize({40u, 8u}));
    term.feed("\x1B]2;ArenaB\x07\x1B]9;9;/cross/pmr/cwd\x07" "FIRST_ARENA");

    vt::ScreenBuffer dst {arena_a}, src {arena_b};
    EXPECT_EQ(dst.reserve({0u, 0u}), vt::make_error_code(vt::errc::invalid_argument));
    ASSERT_EQ(dst.reserve(term.getScreenBufferCapacity()), std::error_code {});
    ASSERT_EQ(src.reserve(term.getScreenBufferCapacity()), std::error_code {});
    read_updated(term, src);

    const auto check_moved = [&](const vt::ScreenBuffer & buf) {
        EXPECT_EQ(&buf.getMemoryResource(), &arena_b); EXPECT_EQ(buf.getTitle(), "ArenaB");
        EXPECT_EQ(buf.getWorkingDirectory(), "/cross/pmr/cwd"); EXPECT_EQ(row_text(buf, 0u), "FIRST_ARENA");
    };
    dst = std::move(src);
    check_moved(dst);
    EXPECT_TRUE(src.isEmpty()); EXPECT_EQ(&src.getMemoryResource(), &arena_b);
    EXPECT_EQ(src.getRevision(), 0u); EXPECT_TRUE(src.getWorkingDirectory().empty());

    vt::ScreenBuffer * self_p = &dst;
    dst = std::move(*self_p);
    check_moved(dst);
    EXPECT_TRUE(dst.getRow(99u).empty());

    std::pmr::string text;
    ASSERT_EQ(dst.extractText({0u, 10u}, {0u, 0u}, text), std::error_code {}); EXPECT_EQ(text, "FIRST_ARENA");
    dst.clear();
    EXPECT_TRUE(dst.isEmpty()); EXPECT_EQ(dst.getRevision(), 0u);
    EXPECT_EQ(dst.getSize(), (vt::TerminalSize {0u, 0u})); EXPECT_TRUE(dst.getWorkingDirectory().empty());
    ASSERT_EQ(dst.extractText({0u, 0u}, {0u, 3u}, text), std::error_code {}); EXPECT_TRUE(text.empty());
}

TEST(VirtualTerminalApi, WakeTargetsAndReplyRingSemantics)
{
    AtomicWakeTarget screen_wake {}, reply_wake {}, bell_wake {};
    vt::VirtualTerminalOptions options;
    options.setSize({20u, 4u}).setReplyBufferBytes(10u)
        .setWakeTarget(vt::EWakeTargetKind::Screen, screen_wake).setWakeTarget(vt::EWakeTargetKind::Reply, reply_wake)
        .setWakeTarget(vt::EWakeTargetKind::Bell, bell_wake).setWakeTarget(static_cast<vt::EWakeTargetKind>(99u), reply_wake);
    vt::VirtualTerminal term = make_term(options);
    term.setWakeTarget(static_cast<vt::EWakeTargetKind>(255u), reply_wake);
    EXPECT_EQ(options.getWakeTarget(static_cast<vt::EWakeTargetKind>(99u)), vt::utils::AnyWakeableRef {});
    const auto pending = [&] { return term.getSnapshot().getPendingReplyBytes(); };

    // DSR followed immediately by ESC c clears the reply ring -> must NOT wake Reply.
    term.feed("\x1B[6n\x1B" "c");
    EXPECT_EQ(reply_wake.count(), 0u); EXPECT_EQ(pending(), 0u); EXPECT_TRUE(drain_replies(term).empty());

    // Partial 2-byte read drains the remaining reply bytes accurately.
    term.feed("\x1B[2;3H\x1B[6n");
    EXPECT_EQ(reply_wake.count(), 1u);
    std::array<char, 2> tiny {};
    EXPECT_EQ(term.readReplies(tiny), 2u);
    EXPECT_EQ(std::string(tiny.data(), 2u) + drain_replies(term), "\x1B[2;3R"); EXPECT_EQ(pending(), 0u);

    // 10-byte ring: 6B fits, second 6B rejected atomically (no extra wake), then 4B+6B wraps cleanly.
    term.feed("\x1B[1;1H\x1B[6n");
    EXPECT_EQ(pending(), 6u); EXPECT_EQ(reply_wake.count(), 2u);
    term.feed("\x1B[6n");
    EXPECT_EQ(pending(), 6u); EXPECT_EQ(reply_wake.count(), 2u); EXPECT_EQ(drain_replies(term), "\x1B[1;1R");
    term.feed("\x1B[5n"); EXPECT_EQ(pending(), 4u);
    term.feed("\x1B[2;3H\x1B[6n");
    EXPECT_EQ(pending(), 10u); EXPECT_EQ(drain_replies(term), "\x1B[0n\x1B[2;3R");

    // BEL coalesces wake notifications per feed() batch without waking Screen.
    const std::size_t screen_wakes = screen_wake.count();
    term.feed("\x07\x07");
    EXPECT_EQ(term.getSnapshot().getBellCount(), 2u); EXPECT_EQ(bell_wake.count(), 1u); EXPECT_EQ(screen_wake.count(), screen_wakes);
    term.feed("\x07");
    EXPECT_EQ(term.getSnapshot().getBellCount(), 3u); EXPECT_EQ(bell_wake.count(), 2u);
}

TEST(VirtualTerminalApi, EscapeRisPerformsCompleteReset)
{
    AtomicWakeTarget screen_wake {}, reply_wake {};
    vt::VirtualTerminal term = make_term(
        vt::VirtualTerminalOptions {}.setSize({20u, 6u}).setMaxScrollbackLines(16u)
            .setWakeTarget(vt::EWakeTargetKind::Screen, screen_wake).setWakeTarget(vt::EWakeTargetKind::Reply, reply_wake));
    term.feed("S0\r\nS1\r\nS2\r\nS3\r\nS4\r\nS5\r\nS6\r\nS7\x1B]2;DirtyTitle\x07\x1B]7;file:///tmp/dirty\x07");
    term.feed("\x1B[?1h\x1B[?6h\x1B[?7l\x1B[?25l\x1B[?1000h\x1B[?1004h\x1B[?1006h\x1B[?2004h\x1B[?1049h\x1B[2;4r\x1B[>5u\x1B(0\x1B" "7\x1B[?2026h\x1B[6n");
    const vt::TerminalSnapshot dirty = term.getSnapshot();
    EXPECT_EQ(dirty.getKittyKeyboardFlags(), 5u); EXPECT_GT(dirty.getPendingReplyBytes(), 0u);
    EXPECT_TRUE(vt::utils::has_flags(dirty.getModes(), vt::ETerminalModeFlags::SynchronizedOutput));

    term.feed("\x1B" "c");
    const vt::TerminalSnapshot clean = term.getSnapshot();
    EXPECT_GT(clean.getRevision(), dirty.getRevision()); EXPECT_EQ(clean.getScrollbackCount(), 0u); EXPECT_EQ(clean.getPendingReplyBytes(), 0u);
    EXPECT_EQ(clean.getMouseMode(), vt::EMouseTrackingMode::None); EXPECT_EQ(clean.getKittyKeyboardFlags(), 0u);
    EXPECT_EQ(clean.getModes(), vt::ETerminalModeFlags::AutoWrap | vt::ETerminalModeFlags::CursorVisible);
    EXPECT_EQ(clean.getCursor().getPosition(), (vt::GridPosition {0u, 0u})); EXPECT_TRUE(clean.getCursor().isVisible());

    vt::ScreenBuffer screen = read_screen(term);
    EXPECT_TRUE(screen.getTitle().empty()); EXPECT_TRUE(screen.getWorkingDirectory().empty()); EXPECT_FALSE(screen.isAlternateScreen());

    // DEC graphics charset and saved cursor reset ('q' renders ASCII, restore goes to 0,0); reset() clears CWD.
    term.feed("q\x1B" "8"); read_updated(term, screen);
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U'q'); EXPECT_EQ(screen.getCursor().getPosition(), (vt::GridPosition {0u, 0u}));
    term.feed("\x1B]9;9;/tmp/reset\x07"); term.reset(); read_updated(term, screen);
    EXPECT_TRUE(screen.getWorkingDirectory().empty());
}

TEST(VirtualTerminalApi, AutoWrapCursorEraseAndScrollRegion)
{
    vt::VirtualTerminal wrap_term = make_term({5u, 4u});
    wrap_term.feed("ABCDE\r\n1234567");
    const vt::ScreenBuffer wrapped = read_screen(wrap_term);
    EXPECT_EQ(row_text(wrapped, 0u), "ABCDE"); EXPECT_FALSE(wrapped.isRowWrapped(0u));
    EXPECT_EQ(row_text(wrapped, 1u), "12345"); EXPECT_TRUE(wrapped.isRowWrapped(1u));
    EXPECT_EQ(row_text(wrapped, 2u), "67");
    std::pmr::string joined;
    ASSERT_EQ(wrapped.extractText({1u, 0u}, {2u, 4u}, joined), std::error_code {}); EXPECT_EQ(joined, "1234567   ");

    vt::VirtualTerminal term = make_term({20u, 6u});
    term.feed("HEADER\r\nL1\r\nL2\r\nL3\r\nL4\r\nFOOTER\x1B[2;5r\x1B[2;1r\x1B[1;1r\x1B[5;1H\r\nL5");
    vt::ScreenBuffer screen = read_screen(term);
    constexpr std::array<std::string_view, 6> expected_rows {"HEADER", "L2", "L3", "L4", "L5", "FOOTER"};
    for (std::uint16_t r = 0u; r < expected_rows.size(); ++r) { EXPECT_EQ(row_text(screen, r), expected_rows[r]); }

    term.feed("\x1B[r\x1B[1;1H\x1B" "7\x1B[1;4H\x1B[2P\x1B" "8"); read_updated(term, screen);
    EXPECT_EQ(row_text(screen, 0u), "HEAR"); EXPECT_EQ(screen.getCursor().getPosition(), (vt::GridPosition {0u, 0u}));
}

TEST(VirtualTerminalApi, SgrColorsBceWideUtf8AndDecGraphics)
{
    vt::VirtualTerminal term = make_term({20u, 3u});
    // SGR 21 must NOT clear underline; SGR 24 clears underline.
    term.feed("\x1B[1;3;4:3;38;2;80;200;255;48:2::10:20:30mX\x1B[0m\x1B[48;5;208m\x1B[K\x1B[0m\x1B[2;1H\x1B[4;21mU\x1B[24mN");
    const vt::ScreenBuffer screen = read_screen(term);
    const vt::Cell x_cell = screen.getCell(0u, 0u), bce_cell = screen.getCell(0u, 5u);
    EXPECT_EQ(x_cell.getCodepoint(), U'X'); EXPECT_EQ(x_cell.getWidthKind(), vt::ECellWidthKind::Normal);
    EXPECT_TRUE(x_cell.getStyle().isBold()); EXPECT_TRUE(x_cell.getStyle().isItalic()); EXPECT_TRUE(x_cell.getStyle().isUnderlined());
    EXPECT_EQ(x_cell.getStyle().getForeground().getRgb(), (vt::Rgb {80u, 200u, 255u}));
    EXPECT_EQ(x_cell.getStyle().getBackground().getRgb(), (vt::Rgb {10u, 20u, 30u}));
    EXPECT_EQ(bce_cell.getCodepoint(), U' '); EXPECT_EQ(bce_cell.getStyle().getBackground().getIndex(), vt::IndexedColor {208u});
    EXPECT_EQ(vt::utils::to_rgb(bce_cell.getStyle().getBackground()), vt::utils::xterm_color_to_rgb(vt::IndexedColor {208u}));
    EXPECT_EQ(vt::utils::resolve_rgb(vt::Color {}, vt::Rgb {1u, 2u, 3u}), (vt::Rgb {1u, 2u, 3u}));
    EXPECT_TRUE(screen.getCell(1u, 0u).getStyle().isUnderlined()); EXPECT_FALSE(screen.getCell(1u, 1u).getStyle().isUnderlined());

    vt::VirtualTerminal utf8 = make_term({10u, 3u});
    utf8.feed("\xE4\xB8"); utf8.feed("\xAD" "A\x1B[1;2H!\x1B[2;1H\x1B(0qq\x1B(B");
    const vt::ScreenBuffer us = read_screen(utf8);
    EXPECT_EQ(us.getCell(0u, 0u).getCodepoint(), U' '); EXPECT_EQ(us.getCell(0u, 0u).getWidthKind(), vt::ECellWidthKind::Normal);
    EXPECT_EQ(us.getCell(0u, 1u).getCodepoint(), U'!'); EXPECT_EQ(us.getCell(0u, 2u).getCodepoint(), U'A');
    EXPECT_EQ(us.getCell(1u, 0u).getCodepoint(), U'\u2500'); EXPECT_EQ(us.getCell(1u, 1u).getCodepoint(), U'\u2500');
}

TEST(VirtualTerminalApi, ScrollbackAltScreenAndSyncOutput)
{
    AtomicWakeTarget screen_wake {};
    vt::VirtualTerminal term = make_term(
        vt::VirtualTerminalOptions {}.setSize({20u, 4u}).setMaxScrollbackLines(32u).setScrollbackCellCapacity(1024u)
            .setWakeTarget(vt::EWakeTargetKind::Screen, screen_wake));
    for (int i = 1; i <= 10; ++i) { term.feed("LINE_" + std::to_string(i)); if (i < 10) { term.feed("\r\n"); } }
    vt::ScreenBuffer live = read_screen(term, 0u);
    const vt::ScreenBuffer scrolled = read_screen(term, 4u);
    EXPECT_EQ(live.getScrollbackCount(), 6u); EXPECT_EQ(row_text(live, 0u), "LINE_7"); EXPECT_EQ(row_text(live, 3u), "LINE_10");
    EXPECT_EQ(scrolled.getScrollOffset(), 4u); EXPECT_EQ(row_text(scrolled, 0u), "LINE_3"); EXPECT_EQ(row_text(scrolled, 3u), "LINE_6");

    const std::size_t wakes_before_clear = screen_wake.count();
    term.clearScrollback();
    EXPECT_EQ(term.getSnapshot().getScrollbackCount(), 0u); EXPECT_EQ(screen_wake.count(), wakes_before_clear + 1u);

    const std::uint64_t rev_sync = term.getSnapshot().getRevision();
    term.feed("\x1B[?2026h\x1B[?1049h\x1B[H" "ALT_FRAME_PART1");
    EXPECT_EQ(term.getSnapshot().getRevision(), rev_sync);
    term.feed("_PART2\x1B[?2026l");
    EXPECT_GT(term.getSnapshot().getRevision(), rev_sync);
    read_updated(term, live); EXPECT_TRUE(live.isAlternateScreen()); EXPECT_EQ(row_text(live, 0u), "ALT_FRAME_PART1_PART");

    term.feed("\x1B[?1049l"); read_updated(term, live);
    EXPECT_FALSE(live.isAlternateScreen()); EXPECT_EQ(row_text(live, 0u), "LINE_7");
    EXPECT_EQ(row_text(live, 3u), "LINE_10"); EXPECT_EQ(live.getCursor().getPosition(), (vt::GridPosition {3u, 7u}));

    const std::uint64_t rev_flush = term.getSnapshot().getRevision();
    term.feed("\x1B[?2026h\x1B[1;1HSYNC\x1B[K"); EXPECT_EQ(term.getSnapshot().getRevision(), rev_flush);
    term.flushSynchronizedOutput();
    EXPECT_GT(term.getSnapshot().getRevision(), rev_flush);
    EXPECT_FALSE(vt::utils::has_flags(term.getSnapshot().getModes(), vt::ETerminalModeFlags::SynchronizedOutput));
    read_updated(term, live); EXPECT_EQ(row_text(live, 0u), "SYNC");
}

TEST(VirtualTerminalApi, QueriesTitleThemeDecrqmAndKittyProtocol)
{
    AtomicWakeTarget reply_wake {};
    vt::VirtualTerminal term = make_term(
        vt::VirtualTerminalOptions {}.setSize({40u, 10u})
            .setDefaultForeground({0xE0u, 0xE4u, 0xEAu}).setDefaultBackground({0x12u, 0x16u, 0x1Eu})
            .setWakeTarget(vt::EWakeTargetKind::Reply, reply_wake));
    term.feed("\x1B]2;Agy Session\x07\x1B[3;7H\x1B[6n\x1B[?2026$p\x1B]10;?\x07\x1B]11;?\x07\x1B[>1u\x1B[?u");
    const std::string replies = drain_replies(term);
    for (const std::string_view expected : {"\x1B[3;7R", "\x1B[?2026;2$y", "\x1B]10;rgb:e0e0/e4e4/eaea\x1B\\", "\x1B]11;rgb:1212/1616/1e1e\x1B\\", "\x1B[?1u"}) {
        EXPECT_NE(replies.find(expected), std::string::npos) << replies;
    }
    EXPECT_EQ(reply_wake.count(), 1u); EXPECT_EQ(read_screen(term).getTitle(), "Agy Session");
    EXPECT_EQ(term.getSnapshot().getKittyKeyboardFlags(), 1u);
    term.feed("\x1B[<1u"); EXPECT_EQ(term.getSnapshot().getKittyKeyboardFlags(), 0u);

    term.feed("\x1B[?6h\x1B[?1000h\x1B[?1047h\x1B[?6$p\x1B[?1000$p\x1B[?1047$p\x1B[?9$p\x1B[?1002$p\x1B[?1003$p");
    const std::string decrqm = drain_replies(term);
    for (const std::string_view expected : {"\x1B[?6;1$y", "\x1B[?1000;1$y", "\x1B[?1047;1$y", "\x1B[?9;2$y", "\x1B[?1002;2$y", "\x1B[?1003;2$y"}) {
        EXPECT_NE(decrqm.find(expected), std::string::npos) << decrqm;
    }
}

TEST(VirtualTerminalApi, ModeOnlyChangesUpdateAndSkipNoOps)
{
    AtomicWakeTarget screen_wake {};
    vt::VirtualTerminal term = make_term(vt::VirtualTerminalOptions {}.setSize({20u, 4u}).setWakeTarget(vt::EWakeTargetKind::Screen, screen_wake));
    vt::ScreenBuffer screen = read_screen(term);
    struct ModeCase { std::string_view m_seq; vt::ETerminalModeFlags m_flag; bool m_expected; };
    const std::array<ModeCase, 5> cases {{
        {"\x1B[?2004h", vt::ETerminalModeFlags::BracketedPaste, true},
        {"\x1B[?1004h", vt::ETerminalModeFlags::FocusReporting, true},
        {"\x1B[?1006h", vt::ETerminalModeFlags::SgrMouse, true},
        {"\x1B[?1h", vt::ETerminalModeFlags::ApplicationCursorKeys, true},
        {"\x1B[?7l", vt::ETerminalModeFlags::AutoWrap, false},
    }};
    for (const auto & tc : cases) {
        const std::uint64_t rev = term.getSnapshot().getRevision();
        const std::size_t wakes = screen_wake.count();
        term.feed(tc.m_seq);
        EXPECT_GT(term.getSnapshot().getRevision(), rev) << tc.m_seq; EXPECT_EQ(screen_wake.count(), wakes + 1u) << tc.m_seq;
        read_updated(term, screen); EXPECT_EQ(vt::utils::has_flags(screen.getModes(), tc.m_flag), tc.m_expected) << tc.m_seq;
        const std::uint64_t rev_rep = term.getSnapshot().getRevision();
        const std::size_t wakes_rep = screen_wake.count();
        term.feed(tc.m_seq);
        EXPECT_EQ(term.getSnapshot().getRevision(), rev_rep) << tc.m_seq; EXPECT_EQ(screen_wake.count(), wakes_rep) << tc.m_seq;
    }
    EXPECT_TRUE(screen.isBracketedPasteEnabled()); EXPECT_TRUE(screen.isFocusReportingEnabled()); EXPECT_FALSE(screen.isMouseTrackingEnabled());

    // ?1000h updates ScreenBuffer mouse mode; ?1002l must NOT disable ?1000.
    term.feed("\x1B[?1000h"); read_updated(term, screen);
    EXPECT_EQ(screen.getMouseMode(), vt::EMouseTrackingMode::Normal); EXPECT_TRUE(screen.isMouseTrackingEnabled());
    const std::uint64_t rev_mouse = term.getSnapshot().getRevision();
    term.feed("\x1B[?1002l");
    EXPECT_EQ(term.getSnapshot().getRevision(), rev_mouse); EXPECT_EQ(term.getSnapshot().getMouseMode(), vt::EMouseTrackingMode::Normal);
}

TEST(VirtualTerminalApi, Osc7AndOsc99WorkingDirectoryTracking)
{
    AtomicWakeTarget screen_wake {};
    vt::VirtualTerminal term = make_term(
        vt::VirtualTerminalOptions {}.setSize({40u, 6u}).setMaxSize({40u, 6u}).setWakeTarget(vt::EWakeTargetKind::Screen, screen_wake));
    vt::ScreenBuffer screen;
    struct CwdCase { std::string_view m_seq; std::string_view m_expected; };
    const std::array<CwdCase, 8> valid_cases {{
        {"\x1B]7;file:///tmp/plain\x07", "/tmp/plain"},
        {"\x1B]7;FILE://my-host/home/u/my%20dir/%E4%B8%AD\x1B\\", "/home/u/my dir/\xE4\xB8\xAD"},
        {"\x1B]7;file:///C:/Users/foo\x07", "C:/Users/foo"}, {"\x1B]7;file:///D%3A\x07", "D:"}, {"\x1B]7;file:///C:foo\x07", "/C:foo"},
        {"\x1B]9;9;C:\\Work\\proj\x07", "C:\\Work\\proj"}, {"\x1B]9;9;\"C:\\Users\\Alice Smith\"\x1B\\", "C:\\Users\\Alice Smith"},
        {"\x1B]9;9;\"unmatched\x07", "\"unmatched"},
    }};
    for (const auto & tc : valid_cases) {
        term.feed(tc.m_seq); read_updated(term, screen); EXPECT_EQ(screen.getWorkingDirectory(), tc.m_expected) << tc.m_seq;
    }
    const std::uint64_t rev_same = term.getSnapshot().getRevision();
    const std::size_t wakes_same = screen_wake.count();
    term.feed("\x1B]9;9;\"unmatched\x07");
    EXPECT_EQ(term.getSnapshot().getRevision(), rev_same); EXPECT_EQ(screen_wake.count(), wakes_same);

    constexpr char k_osc99_nul[] = "\x1B]9;9;/bad\0path\x07";
    const std::array<std::string_view, 9> ignored_cases {{
        "\x1B]7;file:///bad%ZZ\x07", "\x1B]7;file:///bad%2\x07", "\x1B]7;file:///bad%00x\x07",
        "\x1B]7;https://example.com/foo\x07", "\x1B]7;file://host-only\x07", "\x1B]9;4;1;50\x07",
        "\x1B]9;1;notice\x07", "\x1B]9;plain-toast\x07", std::string_view {k_osc99_nul, sizeof(k_osc99_nul) - 1u},
    }};
    for (const std::string_view bad : ignored_cases) { term.feed(bad); EXPECT_EQ(term.getSnapshot().getRevision(), rev_same) << bad; }

    std::string long_path = "/a";
    long_path.append(vt::config::k_default_working_directory_max_bytes + 128u, 'x');
    term.feed("\x1B]7;file://" + long_path + "\x07"); read_updated(term, screen);
    EXPECT_EQ(screen.getWorkingDirectory().size(), vt::config::k_default_working_directory_max_bytes);
}

TEST(VirtualTerminalApi, InputEncodingKeysPasteMouseAndFocus)
{
    vt::VirtualTerminal term = make_term({80u, 24u});
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Enter, 0u, vt::EKeyModifierFlags::None}), "\r");
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Enter, 0u, vt::EKeyModifierFlags::Shift}), "\x1B[13;2u");
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Tab, 0u, vt::EKeyModifierFlags::Shift}), "\x1B[Z");
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Up, 0u, vt::EKeyModifierFlags::None}), "\x1B[A");
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Character, U'c', vt::EKeyModifierFlags::Control}), "\x03");
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Left, 0u, vt::EKeyModifierFlags::Control}), "\x1B[1;5D");
    EXPECT_TRUE(vt::utils::has_flags(vt::EKeyModifierFlags::Shift | vt::EKeyModifierFlags::Control, vt::EKeyModifierFlags::Shift));
    EXPECT_EQ(vt::utils::bit_or(vt::EKeyModifierFlags::Alt, vt::EKeyModifierFlags::Shift), vt::EKeyModifierFlags::Alt | vt::EKeyModifierFlags::Shift);
    { using namespace vt::utils::operators; EXPECT_EQ(ECustomFlags::A | ECustomFlags::B, vt::utils::bit_or(ECustomFlags::A, ECustomFlags::B)); }

    term.feed("\x1B[?1h\x1B[?2004h\x1B[?1000h\x1B[?1006h\x1B[?1004h");
    EXPECT_EQ(term.encodeKey({vt::EKeyCode::Up, 0u, vt::EKeyModifierFlags::None}), "\x1BOA");
    std::pmr::string pasted;
    ASSERT_EQ(term.encodePaste("a\r\nb\x1B[201~c", pasted), std::error_code {}); EXPECT_EQ(pasted, "\x1B[200~a\nb" "c\x1B[201~");
    EXPECT_EQ(term.encodeMouse({vt::EMouseEventKind::Press, vt::EMouseButton::Left, {4u, 9u}, vt::EKeyModifierFlags::None}), "\x1B[<0;10;5M");
    EXPECT_EQ(term.encodeMouse({vt::EMouseEventKind::Release, vt::EMouseButton::Left, {4u, 9u}, vt::EKeyModifierFlags::None}), "\x1B[<0;10;5m");
    EXPECT_EQ(term.encodeFocus(true), "\x1B[I"); EXPECT_EQ(term.encodeFocus(false), "\x1B[O");
}

TEST(VirtualTerminalApi, ResizeWideClipVerticalAnchorAndAtomicFeed)
{
    vt::VirtualTerminal wide_term = make_term({10u, 4u});
    wide_term.feed("AB中文CD"); ASSERT_EQ(wide_term.resize({3u, 4u}), std::error_code {});
    vt::ScreenBuffer screen = read_screen(wide_term);
    EXPECT_EQ(screen.getCols(), 3u);
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U'A'); EXPECT_EQ(screen.getCell(0u, 1u).getCodepoint(), U'B');
    EXPECT_EQ(screen.getCell(0u, 2u).getCodepoint(), U' '); EXPECT_EQ(screen.getCell(0u, 2u).getWidthKind(), vt::ECellWidthKind::Normal);
    ASSERT_EQ(wide_term.resize({12u, 6u}), std::error_code {}); read_updated(wide_term, screen);
    EXPECT_EQ(screen.getSize(), (vt::TerminalSize {12u, 6u}));
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U'A'); EXPECT_EQ(screen.getCell(0u, 1u).getCodepoint(), U'B');

    vt::VirtualTerminal v_term = make_term(vt::VirtualTerminalOptions {}.setSize({20u, 6u}).setMaxScrollbackLines(32u));
    v_term.feed("R0\r\nR1\r\nR2\r\nR3\r\nR4\r\nPROMPT>");
    ASSERT_EQ(v_term.resize({20u, 4u}), std::error_code {}); read_updated(v_term, screen);
    EXPECT_EQ(screen.getScrollbackCount(), 2u); EXPECT_EQ(row_text(screen, 0u), "R2");
    EXPECT_EQ(row_text(screen, 3u), "PROMPT>"); EXPECT_EQ(screen.getCursor().getPosition().getRow(), 3u);
    ASSERT_EQ(v_term.resize({20u, 6u}), std::error_code {}); read_updated(v_term, screen);
    EXPECT_EQ(screen.getScrollbackCount(), 0u); EXPECT_EQ(row_text(screen, 0u), "R0");
    EXPECT_EQ(row_text(screen, 5u), "PROMPT>"); EXPECT_EQ(screen.getCursor().getPosition().getRow(), 5u);

    vt::VirtualTerminal atomic_term = make_term({20u, 5u});
    const std::uint64_t rev_before = atomic_term.getSnapshot().getRevision();
    ASSERT_EQ(atomic_term.resizeAndFeed({40u, 10u}, "\x1B]7;file://host/tmp/work\x07HELLO"), std::error_code {});
    EXPECT_EQ(atomic_term.getSnapshot().getRevision(), rev_before + 1u); EXPECT_EQ(atomic_term.copyWorkingDirectory(), "/tmp/work");
    read_updated(atomic_term, screen); EXPECT_EQ(screen.getSize(), (vt::TerminalSize {40u, 10u})); EXPECT_EQ(row_text(screen, 0u), "HELLO");
    EXPECT_EQ(atomic_term.resizeAndFeed({0u, 10u}, "IGNORED"), vt::make_error_code(vt::errc::invalid_argument));
    EXPECT_EQ(atomic_term.getSnapshot().getRevision(), rev_before + 1u); EXPECT_EQ(atomic_term.copyWorkingDirectory(), "/tmp/work");
}

TEST(VirtualTerminalApi, LazyAllocationAndOomSafety)
{
    EXPECT_TRUE(vt::VirtualTerminalOptions {}.shouldReserveMaxSize());
    CountingMemoryResource resource {};
    {
        constexpr std::size_t k_screen_bytes = 80u * 24u * sizeof(vt::Cell), k_sb_bytes = 8192u * sizeof(vt::Cell);
        vt::VirtualTerminalOptions options;
        options.setSize({20u, 4u}).setMaxSize({80u, 24u}).setMaxScrollbackLines(100u)
            .setScrollbackCellCapacity(8192u).setReplyBufferBytes(128u).setMemoryResource(resource);
        vt::VirtualTerminal term = make_term(options);
        const auto has_alt = [&] { return vt::utils::has_flags(term.getSnapshot().getModes(), vt::ETerminalModeFlags::AlternateScreen); };
        EXPECT_EQ(resource.countSize(k_screen_bytes), 1u); EXPECT_EQ(resource.countSize(k_sb_bytes), 0u);

        const std::size_t allocs_resize = resource.m_alloc_calls;
        ASSERT_EQ(term.resize({40u, 8u}), std::error_code {}); EXPECT_EQ(resource.m_alloc_calls, allocs_resize);
        ASSERT_EQ(term.resize({20u, 4u}), std::error_code {});

        term.feed("KEEP_PRIMARY");
        const std::uint64_t rev_oom = term.getSnapshot().getRevision();
        const std::size_t live_oom = resource.m_live_bytes;
        for (const std::size_t fail_offset : {std::size_t {0u}, std::size_t {1u}}) {
            resource.failAfter(fail_offset); term.feed("\x1B[?1049h");
            EXPECT_FALSE(has_alt()); EXPECT_EQ(term.getSnapshot().getRevision(), rev_oom); EXPECT_EQ(resource.m_live_bytes, live_oom);
        }
        vt::ScreenBuffer screen = read_screen(term);
        EXPECT_FALSE(screen.isAlternateScreen()); EXPECT_EQ(row_text(screen, 0u), "KEEP_PRIMARY");

        const std::size_t alt_attempts = resource.countSize(k_screen_bytes);
        resource.clearFailure(); term.feed("\x1B[?1049h");
        EXPECT_TRUE(has_alt()); EXPECT_EQ(resource.countSize(k_screen_bytes), alt_attempts + 1u);
        const std::size_t allocs_alt = resource.m_alloc_calls;
        term.feed("\x1B[?1049l\x1B[?1049h\x1B[?1049l"); EXPECT_EQ(resource.m_alloc_calls, allocs_alt);
        read_updated(term, screen); EXPECT_EQ(row_text(screen, 0u), "KEEP_PRIMARY");

        const std::size_t live_sb_oom = resource.m_live_bytes;
        resource.failAfter(1u); term.feed("\r\n\r\n\r\n\r\n\r\n");
        EXPECT_EQ(term.getSnapshot().getScrollbackCount(), 0u); EXPECT_EQ(resource.m_live_bytes, live_sb_oom);

        resource.clearFailure(); term.feed("\r\n");
        EXPECT_EQ(term.getSnapshot().getScrollbackCount(), 1u); EXPECT_EQ(resource.countSize(k_sb_bytes), 1u);
        const std::size_t allocs_sb = resource.m_alloc_calls;
        term.feed("A\r\nB\r\nC\r\nD\r\n");
        EXPECT_GT(term.getSnapshot().getScrollbackCount(), 1u); EXPECT_EQ(resource.m_alloc_calls, allocs_sb);
    }
    EXPECT_EQ(resource.m_live_bytes, 0u);
}

TEST(VirtualTerminalApi, DynamicGrowthWithoutReserveMaxSize)
{
    CountingMemoryResource resource {};
    {
        constexpr std::size_t k_init = 10u * 4u * sizeof(vt::Cell), k_grown = 20u * 6u * sizeof(vt::Cell);
        constexpr std::size_t k_regrown = 30u * 8u * sizeof(vt::Cell), k_max = 80u * 24u * sizeof(vt::Cell);
        vt::VirtualTerminalOptions options;
        options.setSize({10u, 4u}).setMaxSize({80u, 24u}).setMaxScrollbackLines(0u)
            .setScrollbackCellCapacity(0u).setReplyBufferBytes(128u).setReserveMaxSize(false).setMemoryResource(resource);
        EXPECT_FALSE(options.shouldReserveMaxSize());
        vt::VirtualTerminal term = make_term(options);
        EXPECT_EQ(resource.countSize(k_init), 1u); EXPECT_EQ(resource.countSize(k_max), 0u);

        term.feed("GROW_ME"); ASSERT_EQ(term.resize({20u, 6u}), std::error_code {});
        EXPECT_EQ(resource.countSize(k_grown), 1u); EXPECT_EQ(resource.countSize(k_max), 0u);
        vt::ScreenBuffer screen = read_screen(term); EXPECT_EQ(row_text(screen, 0u), "GROW_ME");

        term.feed("\x1B[?1049h\x1B[HALT_OK");
        EXPECT_EQ(resource.countSize(k_grown), 2u); EXPECT_EQ(resource.countSize(k_max), 0u);
        term.feed("\x1B[?1049l"); ASSERT_EQ(term.resize({30u, 8u}), std::error_code {});
        EXPECT_EQ(resource.countSize(k_regrown), 1u);
        term.feed("\x1B[?1049h\x1B[HALT_30X8");
        EXPECT_EQ(resource.countSize(k_regrown), 2u); EXPECT_EQ(resource.countSize(k_max), 0u);
        read_updated(term, screen); EXPECT_EQ(screen.getSize(), (vt::TerminalSize {30u, 8u})); EXPECT_EQ(row_text(screen, 0u), "ALT_30X8");
    }
    EXPECT_EQ(resource.m_live_bytes, 0u);
}

TEST(VirtualTerminalApi, UnifiedHandleSubsystemWorks)
{
    int destroyed = 0;
    {
        using unique_t = vt::utils::UniqueHandle<int, CountingHandleTraits>;
        unique_t unique_uh;
        EXPECT_FALSE(unique_uh.isValid());
        unique_uh.reset(42, CountingHandleTraits {&destroyed});
        unique_t::borrowed_t borrowed_bh = unique_uh.borrow();
        EXPECT_EQ(borrowed_bh.get(), 42); EXPECT_EQ(borrowed_bh, unique_uh);
        std::unordered_set<unique_t::borrowed_t> seen;
        seen.insert(borrowed_bh); EXPECT_TRUE(seen.contains(borrowed_bh));
        auto write_handle = [](int * out_p) { *out_p = 77; };
        write_handle(vt::utils::adopt_out(unique_uh));
        EXPECT_EQ(destroyed, 1); EXPECT_EQ(unique_uh.get(), 77);
    }
    EXPECT_EQ(destroyed, 2);
    bool node_destroyed = false;
    RefCountedNode node {1, &node_destroyed};
    {
        auto shared_sh = vt::utils::SharedHandle<RefCountedNode *>::adopt(&node);
        auto copy_sh = shared_sh;
        EXPECT_EQ(node.m_refs, 2); EXPECT_EQ(copy_sh.borrow().get(), &node);
    }
    EXPECT_TRUE(node_destroyed);
}
