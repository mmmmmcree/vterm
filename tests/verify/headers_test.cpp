#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
    #include <vterm/error.h>
    #include <vterm/utils/color.h>
    #include <vterm/utils/handle.h>
    #include <vterm/utils/storage.h>
#endif

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <limits>
#include <memory_resource>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

#if LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

namespace vt = lcf::vterm;

namespace {

struct AtomicWakeTarget
{
    void wake() noexcept { m_count.fetch_add(1u, std::memory_order_relaxed); }

    std::atomic<std::size_t> m_count {0u};
};

struct NonNoexceptHandleTraits
{
    static constexpr int invalid() noexcept { return -1; }
    static void destroy(int) {}
};

enum class CustomFlags : std::uint8_t { eNone = 0u, eA = 0x1u << 0, eB = 0x1u << 1 };

struct CountingHandleTraits
{
    int * m_destroyed_count_p = nullptr;

    static constexpr int invalid() noexcept { return -1; }
    void destroy(int handle) noexcept
    {
        if (m_destroyed_count_p != nullptr and handle >= 0) { ++(*m_destroyed_count_p); }
    }
};

struct RefCountedNode
{
    void retain() noexcept { ++m_refs; }
    void release() noexcept
    {
        --m_refs;
        if (m_refs == 0 and m_destroyed_p != nullptr) { *m_destroyed_p = true; }
    }

    int m_refs = 1;
    bool * m_destroyed_p = nullptr;
};

} // namespace

template <>
inline constexpr bool lcf::vterm::utils::is_enum_flags_v<CustomFlags> = true;

namespace {

static_assert(vt::wakeable_c<AtomicWakeTarget>);
static_assert(vt::utils::enum_flags_c<vt::TextStyleFlags>);
static_assert(vt::utils::enum_flags_c<vt::TerminalModeFlags>);
static_assert(vt::utils::enum_flags_c<vt::KeyModifierFlags>);
static_assert(vt::vterm_enum_flags_c<vt::KeyModifierFlags>);
static_assert(not vt::utils::enum_flags_c<vt::CellWidthKind>);
#if !LCF_TEST_USE_MODULES
static_assert(sizeof(vt::utils::UniqueHandle<vt::details::VirtualTerminalImpl *>) == sizeof(void *));
static_assert(vt::utils::unique_handle_traits_c<vt::details::VirtualTerminalImpl *, vt::utils::unique_handle_traits<vt::details::VirtualTerminalImpl *>>);
#endif
static_assert(sizeof(vt::VirtualTerminal) == sizeof(void *));
static_assert(vt::utils::unique_handle_traits_c<int, CountingHandleTraits>);
static_assert(not vt::utils::unique_handle_traits_c<int, NonNoexceptHandleTraits>);
static_assert(vt::utils::shared_handle_traits_c<RefCountedNode *, vt::utils::shared_handle_traits<RefCountedNode *>>);
static_assert(std::same_as<decltype(std::declval<vt::Color>().getIndex()), std::optional<vt::IndexedColor>>);
static_assert(vt::TerminalSize {}.isEmpty());
static_assert(vt::TerminalSize {}.getCols() == 0u and vt::TerminalSize {}.getRows() == 0u);
static_assert(std::same_as<decltype(std::declval<vt::CursorState>().getPosition()), vt::GridPosition>);
static_assert(std::same_as<decltype(std::declval<vt::MouseEvent>().getPosition()), vt::GridPosition>);
static_assert(std::same_as<decltype(std::declval<vt::Cell>().getWidthKind()), vt::CellWidthKind>);

std::string row_ascii(const vt::ScreenBuffer & screen, std::uint16_t row)
{
    std::pmr::string out;
    (void)screen.extractText({row, 0u}, {row, static_cast<std::uint16_t>(screen.getCols() - 1u)}, out);
    return std::string {out};
}

std::string trim_right(std::string text)
{
    while (not text.empty() and text.back() == ' ') { text.pop_back(); }
    return text;
}

std::string drain_replies(vt::VirtualTerminal & term)
{
    std::string out;
    std::array<char, 64> chunk {};
    while (true) {
        const std::size_t n = term.readReplies(chunk);
        if (n == 0u) { break; }
        out.append(chunk.data(), n);
    }
    return out;
}

} // namespace

TEST(VirtualTerminalApi, ValidatesOptionsAndFitsPmrBudgetWithoutSpill)
{
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({0u, 24u})).has_value());
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({80u, 0u})).has_value());
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setReplyBufferBytes(0u)).has_value());
    EXPECT_STREQ(vt::error_category().name(), "lcf.vterm");
    EXPECT_EQ(vt::make_error_code(vt::errc::invalid_argument).category(), vt::error_category());

    vt::VirtualTerminalOptions options;
    options
        .setSize({40u, 12u})
        .setMaxSize({80u, 24u})
        .setMaxScrollbackLines(64u)
        .setScrollbackCellCapacity(2048u)
        .setReplyBufferBytes(512u);

    const vt::StorageRequirements vt_req = vt::utils::storage_requirements_of<vt::VirtualTerminal>(options);
    const vt::StorageRequirements vt_const_req = vt::utils::storage_requirements_of<const vt::VirtualTerminal>(options);
    const vt::StorageRequirements sb_req = vt::utils::storage_requirements_of<vt::ScreenBuffer>(options.getScreenBufferCapacity());
    const vt::StorageRequirements sb_const_req = vt::utils::storage_requirements_of<const vt::ScreenBuffer>(options.getScreenBufferCapacity());
    EXPECT_EQ(vt_req, vt_const_req);
    EXPECT_EQ(sb_req, sb_const_req);
    ASSERT_FALSE(vt_req.isEmpty());
    ASSERT_FALSE(sb_req.isEmpty());

    const vt::StorageRequirements scratch_req = vt::utils::storage_requirements_of<char>(2048u);
    const vt::StorageRequirements total = vt_req + sb_req + scratch_req;
    std::vector<std::byte> storage(total.getSizeBytes() + total.getAlignment() * 4u);
    std::pmr::monotonic_buffer_resource arena {storage.data(), storage.size(), std::pmr::null_memory_resource()};

    options.setMemoryResource(arena);
    EXPECT_EQ(&options.getMemoryResource(), &arena);
    vt::VirtualTerminalOptions cleared = options;
    cleared.clearMemoryResource();
    EXPECT_EQ(&cleared.getMemoryResource(), std::pmr::get_default_resource());

    auto expected = vt::make_virtual_terminal(options);
    ASSERT_TRUE(expected.has_value()) << expected.error().message();

    vt::ScreenBuffer screen {arena};
    EXPECT_TRUE(screen.isEmpty());
    ASSERT_EQ(screen.reserve(expected->getScreenBufferCapacity()), std::error_code {});

    // Exercise feed, queries (DSR/DECRQM/OSC 10/11), resize within max_size, readScreen, encode*, and extractText strictly inside PMR.
    expected->feed("\x1B]2;PMR\x07\x1B[?2004hPMR_OK\x1B[6n\x1B[?2026$p\x1B]10;?\x07\x1B]11;?\x07\r\n");
    ASSERT_EQ(expected->resize({60u, 16u}), std::error_code {});
    const auto status = expected->readScreen(screen);
    ASSERT_TRUE(status.has_value());
    EXPECT_EQ(*status, vt::ReadStatus::eUpdated);
    EXPECT_FALSE(screen.isEmpty());

    std::pmr::string extracted {&arena};
    extracted.reserve(256u);
    ASSERT_EQ(screen.extractText({0u, 0u}, {0u, 5u}, extracted), std::error_code {});
    EXPECT_EQ(extracted, "PMR_OK");

    std::pmr::string pasted {&arena};
    pasted.reserve(256u);
    ASSERT_EQ(expected->encodePaste("hello\r\nworld", pasted), std::error_code {});
    EXPECT_EQ(pasted, "\x1B[200~hello\nworld\x1B[201~");
    EXPECT_EQ(expected->encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModifierFlags::eShift}).view(), "\x1B[13;2u");

    // Unchanged revision skips copy cleanly.
    const auto skipped = expected->readScreen(screen);
    ASSERT_TRUE(skipped.has_value());
    EXPECT_EQ(*skipped, vt::ReadStatus::eUnchanged);

    // Overflow clamping in StorageRequirements uses std::numeric_limits.
    const vt::StorageRequirements huge {std::numeric_limits<std::size_t>::max() - 4u, 8u};
    EXPECT_EQ((huge + vt::StorageRequirements {16u, 8u}).getSizeBytes(), std::numeric_limits<std::size_t>::max());
}

TEST(VirtualTerminalApi, DefaultAndMovedFromTerminalAreNullSafe)
{
    vt::VirtualTerminal default_term;
    EXPECT_FALSE(static_cast<bool>(default_term));

    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 6u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal owner = std::move(*expected);
    vt::VirtualTerminal moved_from = std::move(expected.value());
    EXPECT_TRUE(static_cast<bool>(owner));
    EXPECT_FALSE(static_cast<bool>(moved_from));

    for (vt::VirtualTerminal * term_p : {&default_term, &moved_from}) {
        AtomicWakeTarget wake {};
        term_p->feed("\x1B[2Jhello\x1B[6n");
        EXPECT_EQ(term_p->resize({10u, 5u}), vt::make_error_code(vt::errc::invalid_argument));
        term_p->reset();
        term_p->clearScrollback();
        term_p->flushSynchronizedOutput();
        term_p->setWakeTarget(vt::WakeTargetKind::eScreen, wake);
        std::array<char, 16> buf {};
        EXPECT_EQ(term_p->readReplies(buf), 0u);
        EXPECT_TRUE(term_p->encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModifierFlags::eNone}).isEmpty());
        std::pmr::string paste {"stale"};
        EXPECT_EQ(term_p->encodePaste("abc", paste), vt::make_error_code(vt::errc::invalid_argument));
        EXPECT_TRUE(paste.empty());
        EXPECT_TRUE(term_p->encodeMouse({vt::MouseEventKind::ePress, vt::MouseButton::eLeft, {0u, 0u}, vt::KeyModifierFlags::eNone}).isEmpty());
        EXPECT_TRUE(term_p->encodeFocus(true).isEmpty());
        EXPECT_EQ(term_p->getSnapshot(), vt::TerminalSnapshot {});
        EXPECT_EQ(term_p->getScreenBufferCapacity(), vt::ScreenBufferCapacity {});
        vt::ScreenBuffer screen;
        const auto read_res = term_p->readScreen(screen);
        ASSERT_FALSE(read_res.has_value());
        EXPECT_EQ(read_res.error(), vt::make_error_code(vt::errc::invalid_argument));
        EXPECT_EQ(wake.m_count.load(std::memory_order_relaxed), 0u);
    }
}

TEST(VirtualTerminalApi, ScreenBufferCrossPmrMoveAssignment)
{
    std::array<std::byte, 64 * 1024> storage_a {};
    std::array<std::byte, 64 * 1024> storage_b {};
    std::pmr::monotonic_buffer_resource arena_a {storage_a.data(), storage_a.size(), std::pmr::null_memory_resource()};
    std::pmr::monotonic_buffer_resource arena_b {storage_b.data(), storage_b.size(), std::pmr::null_memory_resource()};

    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 4u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);
    term.feed("\x1B]2;ArenaB\x07" "FIRST_ARENA");

    vt::ScreenBuffer dst {arena_a};
    ASSERT_EQ(dst.reserve({20u, 4u, 64u}), std::error_code {});
    vt::ScreenBuffer src {arena_b};
    ASSERT_EQ(src.reserve({20u, 4u, 64u}), std::error_code {});
    ASSERT_EQ(term.readScreen(src).value(), vt::ReadStatus::eUpdated);

    // Move-assign across distinct PMR arenas without allocation or std::terminate.
    dst = std::move(src);
    EXPECT_EQ(&dst.getMemoryResource(), &arena_b);
    EXPECT_EQ(dst.getTitle(), "ArenaB");
    EXPECT_EQ(trim_right(row_ascii(dst, 0u)), "FIRST_ARENA");
    EXPECT_TRUE(src.isEmpty());
    EXPECT_EQ(&src.getMemoryResource(), &arena_b);
    EXPECT_EQ(src.getRevision(), 0u);

    // Self move-assignment preserves state cleanly.
    vt::ScreenBuffer * self_p = &dst;
    dst = std::move(*self_p);
    EXPECT_EQ(&dst.getMemoryResource(), &arena_b);
    EXPECT_EQ(dst.getTitle(), "ArenaB");
    EXPECT_EQ(trim_right(row_ascii(dst, 0u)), "FIRST_ARENA");
}

TEST(VirtualTerminalApi, SetWakeTargetBoundsCheckedAndNoSpuriousReplyWake)
{
    AtomicWakeTarget screen_wake {};
    AtomicWakeTarget reply_wake {};
    vt::VirtualTerminalOptions options;
    options
        .setSize({20u, 4u})
        .setWakeTarget(vt::WakeTargetKind::eScreen, screen_wake)
        .setWakeTarget(vt::WakeTargetKind::eReply, reply_wake)
        .setWakeTarget(static_cast<vt::WakeTargetKind>(99u), reply_wake);

    auto expected = vt::make_virtual_terminal(options);
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);
    term.setWakeTarget(static_cast<vt::WakeTargetKind>(255u), reply_wake);
    EXPECT_EQ(options.getWakeTarget(static_cast<vt::WakeTargetKind>(99u)), vt::utils::AnyWakeableRef {});

    // DSR followed immediately by ESC c in the same batch clears the reply ring -> must NOT wake eReply.
    term.feed("\x1B[6n\x1B" "c");
    EXPECT_EQ(reply_wake.m_count.load(std::memory_order_relaxed), 0u);
    EXPECT_EQ(term.getSnapshot().getPendingReplyBytes(), 0u);
    EXPECT_TRUE(drain_replies(term).empty());

    // A normal query leaves bytes in the ring and wakes eReply once; partial reads drain accurately.
    term.feed("\x1B[2;3H\x1B[6n");
    EXPECT_EQ(reply_wake.m_count.load(std::memory_order_relaxed), 1u);
    std::array<char, 2> tiny {};
    EXPECT_EQ(term.readReplies(tiny), 2u);
    std::string combined {tiny.data(), 2u};
    combined.append(drain_replies(term));
    EXPECT_EQ(combined, "\x1B[2;3R");
    EXPECT_EQ(term.getSnapshot().getPendingReplyBytes(), 0u);
}

TEST(VirtualTerminalApi, EscapeRisPerformsCompleteReset)
{
    AtomicWakeTarget reply_wake {};
    AtomicWakeTarget screen_wake {};
    auto expected = vt::make_virtual_terminal(
        vt::VirtualTerminalOptions {}
            .setSize({20u, 6u})
            .setMaxScrollbackLines(16u)
            .setWakeTarget(vt::WakeTargetKind::eScreen, screen_wake)
            .setWakeTarget(vt::WakeTargetKind::eReply, reply_wake));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("S0\r\nS1\r\nS2\r\nS3\r\nS4\r\nS5\r\nS6\r\nS7");
    term.feed("\x1B]2;DirtyTitle\x07");
    term.feed("\x1B[?1h\x1B[?6h\x1B[?7l\x1B[?25l\x1B[?1000h\x1B[?1004h\x1B[?1006h\x1B[?2004h\x1B[?1049h");
    term.feed("\x1B[2;4r\x1B[>5u\x1B(0\x1B" "7\x1B[?2026h\x1B[6n");

    const vt::TerminalSnapshot dirty = term.getSnapshot();
    EXPECT_EQ(dirty.getKittyKeyboardFlags(), 5u);
    EXPECT_GT(dirty.getPendingReplyBytes(), 0u);
    EXPECT_TRUE(vt::utils::has_flags(dirty.getModes(), vt::TerminalModeFlags::eSynchronizedOutput));

    const std::uint64_t rev_before_ris = dirty.getRevision();
    term.feed("\x1B" "c");

    const vt::TerminalSnapshot clean = term.getSnapshot();
    EXPECT_GT(clean.getRevision(), rev_before_ris);
    EXPECT_EQ(clean.getScrollbackCount(), 0u);
    EXPECT_EQ(clean.getPendingReplyBytes(), 0u);
    EXPECT_EQ(clean.getMouseMode(), vt::MouseTrackingMode::eNone);
    EXPECT_EQ(clean.getKittyKeyboardFlags(), 0u);
    EXPECT_EQ(clean.getModes(), vt::TerminalModeFlags::eAutoWrap | vt::TerminalModeFlags::eCursorVisible);
    EXPECT_EQ(clean.getCursor().getPosition(), (vt::GridPosition {0u, 0u}));
    EXPECT_TRUE(clean.getCursor().isVisible());

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_TRUE(screen.getTitle().empty());
    EXPECT_FALSE(screen.isAlternateScreen());

    // Verify DEC graphics charset and saved cursor were reset (q renders ASCII 'q', restore goes to 0,0).
    term.feed("q\x1B" "8");
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U'q');
    EXPECT_EQ(screen.getCursor().getPosition(), (vt::GridPosition {0u, 0u}));
}

TEST(VirtualTerminalApi, DelayedAutoWrapAvoidsPhantomBlankLines)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({5u, 4u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("ABCDE\r\n1234567");

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "ABCDE");
    EXPECT_FALSE(screen.isRowWrapped(0u));
    EXPECT_EQ(trim_right(row_ascii(screen, 1u)), "12345");
    EXPECT_TRUE(screen.isRowWrapped(1u));
    EXPECT_EQ(trim_right(row_ascii(screen, 2u)), "67");

    std::pmr::string joined;
    ASSERT_EQ(screen.extractText({1u, 0u}, {2u, 4u}, joined), std::error_code {});
    EXPECT_EQ(joined, "1234567   ");
}

TEST(VirtualTerminalApi, CursorMovementEraseAndScrollRegion)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 6u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("HEADER\r\nL1\r\nL2\r\nL3\r\nL4\r\nFOOTER");
    term.feed("\x1B[2;5r\x1B[5;1H\r\nL5");

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "HEADER");
    EXPECT_EQ(trim_right(row_ascii(screen, 1u)), "L2");
    EXPECT_EQ(trim_right(row_ascii(screen, 2u)), "L3");
    EXPECT_EQ(trim_right(row_ascii(screen, 3u)), "L4");
    EXPECT_EQ(trim_right(row_ascii(screen, 4u)), "L5");
    EXPECT_EQ(trim_right(row_ascii(screen, 5u)), "FOOTER");

    term.feed("\x1B[r\x1B[1;1H\x1B" "7\x1B[1;4H\x1B[2P\x1B" "8");
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "HEAR");
    EXPECT_EQ(screen.getCursor().getPosition(), (vt::GridPosition {0u, 0u}));
}

TEST(VirtualTerminalApi, SgrColorsColonSubparamsAndBce)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 3u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("\x1B[1;3;4:3;38;2;80;200;255;48:2::10:20:30mX\x1B[0m\x1B[48;5;208m\x1B[K");

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    const vt::Cell x_cell = screen.getCell(0u, 0u);
    EXPECT_EQ(x_cell.getCodepoint(), U'X');
    EXPECT_EQ(x_cell.getWidthKind(), vt::CellWidthKind::eNormal);
    EXPECT_TRUE(x_cell.getStyle().isBold());
    EXPECT_TRUE(x_cell.getStyle().isItalic());
    EXPECT_TRUE(x_cell.getStyle().isUnderlined());
    EXPECT_EQ(x_cell.getStyle().getForeground().getRgb(), (vt::Rgb {80u, 200u, 255u}));
    EXPECT_EQ(x_cell.getStyle().getBackground().getRgb(), (vt::Rgb {10u, 20u, 30u}));

    const vt::Cell bce_cell = screen.getCell(0u, 5u);
    EXPECT_EQ(bce_cell.getCodepoint(), U' ');
    EXPECT_EQ(bce_cell.getStyle().getBackground().getIndex(), vt::IndexedColor {208u});
    EXPECT_EQ(vt::utils::to_rgb(bce_cell.getStyle().getBackground()), vt::utils::xterm_color_to_rgb(vt::IndexedColor {208u}));
    EXPECT_EQ(vt::utils::resolve_rgb(vt::Color {}, vt::Rgb {1u, 2u, 3u}), (vt::Rgb {1u, 2u, 3u}));
}

TEST(VirtualTerminalApi, WideUtf8SplitAcrossChunksAndDecGraphics)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({10u, 3u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("\xE4\xB8");
    term.feed("\xAD" "A");
    term.feed("\x1B[1;2H!");
    term.feed("\x1B[2;1H\x1B(0qq\x1B(B");

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U' ');
    EXPECT_EQ(screen.getCell(0u, 0u).getWidthKind(), vt::CellWidthKind::eNormal);
    EXPECT_EQ(screen.getCell(0u, 1u).getCodepoint(), U'!');
    EXPECT_EQ(screen.getCell(0u, 2u).getCodepoint(), U'A');
    EXPECT_EQ(screen.getCell(1u, 0u).getCodepoint(), U'\u2500');
    EXPECT_EQ(screen.getCell(1u, 1u).getCodepoint(), U'\u2500');
}

TEST(VirtualTerminalApi, ScrollbackHistoryAndViewportScrollOffset)
{
    vt::VirtualTerminalOptions options;
    options.setSize({20u, 4u}).setMaxScrollbackLines(32u).setScrollbackCellCapacity(1024u);
    auto expected = vt::make_virtual_terminal(options);
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    for (int i = 1; i <= 10; ++i) {
        term.feed("LINE_" + std::to_string(i));
        if (i < 10) { term.feed("\r\n"); }
    }

    vt::ScreenBuffer live;
    ASSERT_EQ(term.readScreen(live, 0u).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(live.getScrollbackCount(), 6u);
    EXPECT_EQ(trim_right(row_ascii(live, 0u)), "LINE_7");
    EXPECT_EQ(trim_right(row_ascii(live, 3u)), "LINE_10");

    vt::ScreenBuffer scrolled;
    ASSERT_EQ(term.readScreen(scrolled, 4u).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(scrolled.getScrollOffset(), 4u);
    EXPECT_EQ(trim_right(row_ascii(scrolled, 0u)), "LINE_3");
    EXPECT_EQ(trim_right(row_ascii(scrolled, 3u)), "LINE_6");
}

TEST(VirtualTerminalApi, AlternateScreenAndSynchronizedOutput)
{
    AtomicWakeTarget screen_wake {};
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 4u}).setWakeTarget(vt::WakeTargetKind::eScreen, screen_wake));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("PRIMARY_LINE");
    const std::uint64_t rev_before_sync = term.getSnapshot().getRevision();

    term.feed("\x1B[?2026h\x1B[?1049h\x1B[H" "ALT_FRAME_PART1");
    EXPECT_EQ(term.getSnapshot().getRevision(), rev_before_sync);
    term.feed("_PART2\x1B[?2026l");
    EXPECT_GT(term.getSnapshot().getRevision(), rev_before_sync);

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_TRUE(screen.isAlternateScreen());
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "ALT_FRAME_PART1_PART");

    term.feed("\x1B[?1049l");
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_FALSE(screen.isAlternateScreen());
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "PRIMARY_LINE");
    EXPECT_EQ(screen.getCursor().getPosition().getCol(), 12u);
}

TEST(VirtualTerminalApi, QueriesOscTitleThemeAndKittyProtocol)
{
    AtomicWakeTarget reply_wake {};
    auto expected = vt::make_virtual_terminal(
        vt::VirtualTerminalOptions {}
            .setSize({40u, 10u})
            .setDefaultForeground({0xE0u, 0xE4u, 0xEAu})
            .setDefaultBackground({0x12u, 0x16u, 0x1Eu})
            .setWakeTarget(vt::WakeTargetKind::eReply, reply_wake));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("\x1B]2;Agy Session\x07\x1B[3;7H\x1B[6n\x1B[?2026$p\x1B]10;?\x07\x1B]11;?\x07\x1B[>1u\x1B[?u");

    const std::string replies = drain_replies(term);
    EXPECT_NE(replies.find("\x1B[3;7R"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?2026;2$y"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B]10;rgb:e0e0/e4e4/eaea\x1B\\"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B]11;rgb:1212/1616/1e1e\x1B\\"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?1u"), std::string::npos) << replies;
    EXPECT_EQ(reply_wake.m_count.load(std::memory_order_relaxed), 1u);

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getTitle(), "Agy Session");
    EXPECT_EQ(term.getSnapshot().getKittyKeyboardFlags(), 1u);

    term.feed("\x1B[<1u");
    EXPECT_EQ(term.getSnapshot().getKittyKeyboardFlags(), 0u);
}

TEST(VirtualTerminalApi, InputEncodingKeysPasteMouseAndFocus)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({80u, 24u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    EXPECT_EQ(term.encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModifierFlags::eNone}), "\r");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModifierFlags::eShift}), "\x1B[13;2u");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eTab, 0u, vt::KeyModifierFlags::eShift}), "\x1B[Z");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eUp, 0u, vt::KeyModifierFlags::eNone}), "\x1B[A");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eCharacter, U'c', vt::KeyModifierFlags::eControl}), "\x03");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eLeft, 0u, vt::KeyModifierFlags::eControl}), "\x1B[1;5D");

    const vt::KeyModifierFlags combined_mods = vt::KeyModifierFlags::eShift | vt::KeyModifierFlags::eControl;
    EXPECT_TRUE(vt::utils::has_flags(combined_mods, vt::KeyModifierFlags::eShift));
    EXPECT_EQ(vt::utils::bit_or(vt::KeyModifierFlags::eAlt, vt::KeyModifierFlags::eShift), vt::KeyModifierFlags::eAlt | vt::KeyModifierFlags::eShift);
    {
        using namespace vt::utils::operators;
        EXPECT_EQ(CustomFlags::eA | CustomFlags::eB, vt::utils::bit_or(CustomFlags::eA, CustomFlags::eB));
    }

    term.feed("\x1B[?1h\x1B[?2004h\x1B[?1000h\x1B[?1006h\x1B[?1004h");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eUp, 0u, vt::KeyModifierFlags::eNone}), "\x1BOA");

    std::pmr::string pasted;
    ASSERT_EQ(term.encodePaste("a\r\nb\x1B[201~c", pasted), std::error_code {});
    EXPECT_EQ(pasted, "\x1B[200~a\nb" "c\x1B[201~");
    EXPECT_EQ(term.encodeMouse({vt::MouseEventKind::ePress, vt::MouseButton::eLeft, {4u, 9u}, vt::KeyModifierFlags::eNone}), "\x1B[<0;10;5M");
    EXPECT_EQ(term.encodeMouse({vt::MouseEventKind::eRelease, vt::MouseButton::eLeft, {4u, 9u}, vt::KeyModifierFlags::eNone}), "\x1B[<0;10;5m");
    EXPECT_EQ(term.encodeFocus(true), "\x1B[I");
    EXPECT_EQ(term.encodeFocus(false), "\x1B[O");
}

TEST(VirtualTerminalApi, ResizePreservesContentAndClipsWideEdge)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({10u, 4u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("AB中文CD");
    ASSERT_EQ(term.resize({3u, 4u}), std::error_code {});

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getCols(), 3u);
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U'A');
    EXPECT_EQ(screen.getCell(0u, 1u).getCodepoint(), U'B');
    EXPECT_EQ(screen.getCell(0u, 2u).getCodepoint(), U' ');
    EXPECT_EQ(screen.getCell(0u, 2u).getWidthKind(), vt::CellWidthKind::eNormal);

    ASSERT_EQ(term.resize({12u, 6u}), std::error_code {});
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getCols(), 12u);
    EXPECT_EQ(screen.getRows(), 6u);
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U'A');
    EXPECT_EQ(screen.getCell(0u, 1u).getCodepoint(), U'B');
}

TEST(VirtualTerminalApi, VerticalResizeAnchorsCursorWithScrollback)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 6u}).setMaxScrollbackLines(32u));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("R0\r\nR1\r\nR2\r\nR3\r\nR4\r\nPROMPT>");
    ASSERT_EQ(term.resize({20u, 4u}), std::error_code {});

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getScrollbackCount(), 2u);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "R2");
    EXPECT_EQ(trim_right(row_ascii(screen, 3u)), "PROMPT>");
    EXPECT_EQ(screen.getCursor().getPosition().getRow(), 3u);

    ASSERT_EQ(term.resize({20u, 6u}), std::error_code {});
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getScrollbackCount(), 0u);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "R0");
    EXPECT_EQ(trim_right(row_ascii(screen, 5u)), "PROMPT>");
    EXPECT_EQ(screen.getCursor().getPosition().getRow(), 5u);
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
        EXPECT_EQ(borrowed_bh.get(), 42);
        EXPECT_EQ(borrowed_bh, unique_uh);
        std::unordered_set<unique_t::borrowed_t> seen;
        seen.insert(borrowed_bh);
        EXPECT_TRUE(seen.contains(borrowed_bh));
        auto write_handle = [](int * out_p) { *out_p = 77; };
        write_handle(vt::utils::adopt_out(unique_uh));
        EXPECT_EQ(destroyed, 1);
        EXPECT_EQ(unique_uh.get(), 77);
    }
    EXPECT_EQ(destroyed, 2);

    bool node_destroyed = false;
    RefCountedNode node {1, &node_destroyed};
    {
        auto shared_sh = vt::utils::SharedHandle<RefCountedNode *>::adopt(&node);
        auto copy_sh = shared_sh;
        EXPECT_EQ(node.m_refs, 2);
        EXPECT_EQ(copy_sh.borrow().get(), &node);
    }
    EXPECT_TRUE(node_destroyed);
}

TEST(VirtualTerminalApi, ReplyRingOverflowIsAtomicAndWrapsCleanly)
{
    AtomicWakeTarget reply_wake {};
    auto expected = vt::make_virtual_terminal(
        vt::VirtualTerminalOptions {}
            .setSize({20u, 4u})
            .setReplyBufferBytes(10u)
            .setWakeTarget(vt::WakeTargetKind::eReply, reply_wake));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    // "\x1B[1;1R" is 6 bytes: fits in 10-byte ring.
    term.feed("\x1B[1;1H\x1B[6n");
    EXPECT_EQ(term.getSnapshot().getPendingReplyBytes(), 6u);
    EXPECT_EQ(reply_wake.m_count.load(std::memory_order_relaxed), 1u);

    // Second "\x1B[1;1R" (6 bytes) would exceed 10 bytes -> rejected atomically, no partial bytes, no extra wake.
    term.feed("\x1B[6n");
    EXPECT_EQ(term.getSnapshot().getPendingReplyBytes(), 6u);
    EXPECT_EQ(reply_wake.m_count.load(std::memory_order_relaxed), 1u);
    EXPECT_EQ(drain_replies(term), "\x1B[1;1R");

    // Push 4 bytes ("\x1B[0n"), then push 6 bytes ("\x1B[2;3R") wrapping around ring boundary cleanly.
    term.feed("\x1B[5n");
    EXPECT_EQ(term.getSnapshot().getPendingReplyBytes(), 4u);
    term.feed("\x1B[2;3H\x1B[6n");
    EXPECT_EQ(term.getSnapshot().getPendingReplyBytes(), 10u);
    EXPECT_EQ(drain_replies(term), "\x1B[0n\x1B[2;3R");
}

TEST(VirtualTerminalApi, ModeOnlyChangesUpdateScreenBufferAndSkipNoOps)
{
    AtomicWakeTarget screen_wake {};
    auto expected = vt::make_virtual_terminal(
        vt::VirtualTerminalOptions {}.setSize({20u, 4u}).setWakeTarget(vt::WakeTargetKind::eScreen, screen_wake));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);

    const std::array<std::pair<std::string_view, vt::TerminalModeFlags>, 5> cases {{
        {"\x1B[?2004h", vt::TerminalModeFlags::eBracketedPaste},
        {"\x1B[?1004h", vt::TerminalModeFlags::eFocusReporting},
        {"\x1B[?1006h", vt::TerminalModeFlags::eSgrMouse},
        {"\x1B[?1h", vt::TerminalModeFlags::eApplicationCursorKeys},
        {"\x1B[?7l", vt::TerminalModeFlags::eAutoWrap},
    }};
    for (const auto & [seq, flag] : cases) {
        const std::uint64_t rev_before = term.getSnapshot().getRevision();
        const std::size_t wakes_before = screen_wake.m_count.load(std::memory_order_relaxed);
        term.feed(seq);
        EXPECT_GT(term.getSnapshot().getRevision(), rev_before) << seq;
        EXPECT_EQ(screen_wake.m_count.load(std::memory_order_relaxed), wakes_before + 1u) << seq;
        ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated) << seq;
        const bool expected_set = (seq.back() == 'h');
        EXPECT_EQ(vt::utils::has_flags(screen.getModes(), flag), expected_set) << seq;

        // Repeating the same mode change is a no-op (no revision bump, no spurious eScreen wake).
        const std::uint64_t rev_repeat = term.getSnapshot().getRevision();
        const std::size_t wakes_repeat = screen_wake.m_count.load(std::memory_order_relaxed);
        term.feed(seq);
        EXPECT_EQ(term.getSnapshot().getRevision(), rev_repeat) << seq;
        EXPECT_EQ(screen_wake.m_count.load(std::memory_order_relaxed), wakes_repeat) << seq;
    }

    // ?1000h updates ScreenBuffer mouse mode; ?1002l must NOT disable ?1000.
    term.feed("\x1B[?1000h");
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(screen.getMouseMode(), vt::MouseTrackingMode::eNormal);
    const std::uint64_t rev_mouse = term.getSnapshot().getRevision();
    term.feed("\x1B[?1002l");
    EXPECT_EQ(term.getSnapshot().getRevision(), rev_mouse);
    EXPECT_EQ(term.getSnapshot().getMouseMode(), vt::MouseTrackingMode::eNormal);
}

TEST(VirtualTerminalApi, InvalidDecstbmDecrqmAndSgr21Behavior)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 6u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("R0\r\nR1\r\nR2\r\nR3\r\nR4\r\nR5");
    // Valid region [row 1..4] (1-based 2..5), followed by invalid CSI 2;1 r and CSI 1;1 r which must be ignored.
    term.feed("\x1B[2;5r\x1B[2;1r\x1B[1;1r\x1B[5;1H\r\nNEW");

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "R0");
    EXPECT_EQ(trim_right(row_ascii(screen, 1u)), "R2");
    EXPECT_EQ(trim_right(row_ascii(screen, 4u)), "NEW");
    EXPECT_EQ(trim_right(row_ascii(screen, 5u)), "R5");

    // DECRQM for ?6, ?1000, ?1047 (enabled) and ?9/?1002/?1003 (disabled).
    term.feed("\x1B[?6h\x1B[?1000h\x1B[?1047h\x1B[?6$p\x1B[?1000$p\x1B[?1047$p\x1B[?9$p\x1B[?1002$p\x1B[?1003$p");
    const std::string replies = drain_replies(term);
    EXPECT_NE(replies.find("\x1B[?6;1$y"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?1000;1$y"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?1047;1$y"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?9;2$y"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?1002;2$y"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?1003;2$y"), std::string::npos) << replies;

    // SGR 21 must NOT clear underline; SGR 24 clears underline.
    term.feed("\x1B[?1047l\x1B[1;1H\x1B[4;21mU\x1B[24mN");
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_TRUE(screen.getCell(0u, 0u).getStyle().isUnderlined());
    EXPECT_FALSE(screen.getCell(0u, 1u).getStyle().isUnderlined());
}

TEST(VirtualTerminalApi, FlushSyncClearScrollbackAndScreenBufferBounds)
{
    AtomicWakeTarget screen_wake {};
    auto expected = vt::make_virtual_terminal(
        vt::VirtualTerminalOptions {}.setSize({10u, 3u}).setMaxScrollbackLines(8u).setWakeTarget(vt::WakeTargetKind::eScreen, screen_wake));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("L0\r\nL1\r\nL2\r\nL3\r\nL4");
    EXPECT_EQ(term.getSnapshot().getScrollbackCount(), 2u);
    const std::size_t wakes_before_clear = screen_wake.m_count.load(std::memory_order_relaxed);
    term.clearScrollback();
    EXPECT_EQ(term.getSnapshot().getScrollbackCount(), 0u);
    EXPECT_EQ(screen_wake.m_count.load(std::memory_order_relaxed), wakes_before_clear + 1u);

    const std::uint64_t rev_before_sync = term.getSnapshot().getRevision();
    term.feed("\x1B[?2026h\x1B[1;1HSYNC");
    EXPECT_EQ(term.getSnapshot().getRevision(), rev_before_sync);
    term.flushSynchronizedOutput();
    EXPECT_GT(term.getSnapshot().getRevision(), rev_before_sync);
    EXPECT_FALSE(vt::utils::has_flags(term.getSnapshot().getModes(), vt::TerminalModeFlags::eSynchronizedOutput));

    vt::ScreenBuffer screen;
    ASSERT_EQ(term.readScreen(screen).value(), vt::ReadStatus::eUpdated);
    EXPECT_TRUE(screen.getRow(99u).empty());

    std::pmr::string reversed;
    ASSERT_EQ(screen.extractText({0u, 3u}, {0u, 0u}, reversed), std::error_code {});
    EXPECT_EQ(reversed, "SYNC");

    screen.clear();
    EXPECT_TRUE(screen.isEmpty());
    EXPECT_EQ(screen.getRevision(), 0u);
    EXPECT_EQ(screen.getSize(), (vt::TerminalSize {0u, 0u}));
    ASSERT_EQ(screen.extractText({0u, 0u}, {0u, 3u}, reversed), std::error_code {});
    EXPECT_TRUE(reversed.empty());

    // Huge title capacity saturates cleanly without std::size_t wrap.
    const vt::StorageRequirements huge_sb = vt::utils::storage_requirements_of<vt::ScreenBuffer>(
        vt::ScreenBufferCapacity {.m_max_cols = 4u, .m_max_rows = 4u, .m_max_title_bytes = std::numeric_limits<std::size_t>::max()});
    EXPECT_EQ(huge_sb.getSizeBytes(), std::numeric_limits<std::size_t>::max());
}
