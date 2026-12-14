#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
    #include <vterm/error.h>
    #include <vterm/utils/color.h>
    #include <vterm/utils/storage.h>
#endif

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <memory_resource>
#include <string>
#include <string_view>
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

static_assert(vt::wakeable_c<AtomicWakeTarget>);
static_assert(vt::enum_flags_c<vt::TextStyleFlags>);
static_assert(vt::enum_flags_c<vt::TerminalModeFlags>);
static_assert(vt::enum_flags_c<vt::KeyModFlags>);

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

} // namespace

TEST(VirtualTerminalApi, ValidatesOptionsAndFitsPmrBudgetWithoutSpill)
{
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({0u, 24u})).has_value());
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({80u, 0u})).has_value());
    EXPECT_FALSE(vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setReplyBufferBytes(0u)).has_value());

    vt::VirtualTerminalOptions options;
    options
        .setSize({40u, 12u})
        .setMaxSize({80u, 24u})
        .setMaxScrollbackLines(64u)
        .setScrollbackCellCapacity(2048u)
        .setReplyBufferBytes(512u);

    const vt::StorageRequirements vt_req = vt::storage_requirements_of<vt::VirtualTerminal>(options);
    const vt::StorageRequirements sb_req = vt::storage_requirements_of<vt::ScreenBuffer>(options.getScreenBufferCapacity());
    ASSERT_FALSE(vt_req.isEmpty());
    ASSERT_FALSE(sb_req.isEmpty());

    const vt::StorageRequirements scratch_req = vt::storage_requirements_of<char>(2048u);
    const vt::StorageRequirements total = vt_req + sb_req + scratch_req;
    std::vector<std::byte> storage(total.getSizeBytes() + total.getAlignment() * 4u);
    std::pmr::monotonic_buffer_resource arena {storage.data(), storage.size(), std::pmr::null_memory_resource()};

    options.setMemoryResource(arena);
    auto expected = vt::make_virtual_terminal(options);
    ASSERT_TRUE(expected.has_value()) << expected.error().message();

    vt::ScreenBuffer screen {arena};
    ASSERT_EQ(screen.reserve(expected->getScreenBufferCapacity()), std::error_code {});

    // Exercise feed, queries (DSR/DECRQM/OSC 10/11), resize within max_size, readScreen, encode*, and extractText strictly inside PMR.
    expected->feed("\x1B]2;PMR\x07\x1B[?2004hPMR_OK\x1B[6n\x1B[?2026$p\x1B]10;?\x07\x1B]11;?\x07\r\n");
    ASSERT_EQ(expected->resize({60u, 16u}), std::error_code {});
    const auto updated = expected->readScreen(screen);
    ASSERT_TRUE(updated.has_value());
    EXPECT_TRUE(*updated);

    std::pmr::string extracted {&arena};
    extracted.reserve(256u);
    ASSERT_EQ(screen.extractText({0u, 0u}, {0u, 5u}, extracted), std::error_code {});
    EXPECT_EQ(extracted, "PMR_OK");

    std::pmr::string pasted {&arena};
    pasted.reserve(256u);
    ASSERT_EQ(expected->encodePaste("hello\r\nworld", pasted), std::error_code {});
    EXPECT_EQ(pasted, "\x1B[200~hello\nworld\x1B[201~");
    EXPECT_EQ(expected->encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModFlags::eShift}).view(), "\x1B[13;2u");

    // Unchanged revision skips copy cleanly.
    const auto skipped = expected->readScreen(screen);
    ASSERT_TRUE(skipped.has_value());
    EXPECT_FALSE(*skipped);
}

TEST(VirtualTerminalApi, DelayedAutoWrapAvoidsPhantomBlankLines)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({5u, 4u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("ABCDE\r\n1234567");

    vt::ScreenBuffer screen;
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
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
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "HEADER");
    EXPECT_EQ(trim_right(row_ascii(screen, 1u)), "L2");
    EXPECT_EQ(trim_right(row_ascii(screen, 2u)), "L3");
    EXPECT_EQ(trim_right(row_ascii(screen, 3u)), "L4");
    EXPECT_EQ(trim_right(row_ascii(screen, 4u)), "L5");
    EXPECT_EQ(trim_right(row_ascii(screen, 5u)), "FOOTER");

    term.feed("\x1B[r\x1B[1;1H\x1B" "7\x1B[1;4H\x1B[2P\x1B" "8");
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "HEAR");
    EXPECT_EQ(screen.getCursor().getRow(), 0u);
    EXPECT_EQ(screen.getCursor().getCol(), 0u);
}

TEST(VirtualTerminalApi, SgrColorsColonSubparamsAndBce)
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({20u, 3u}));
    ASSERT_TRUE(expected.has_value());
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("\x1B[1;3;4:3;38;2;80;200;255;48:2::10:20:30mX\x1B[0m\x1B[48;5;208m\x1B[K");

    vt::ScreenBuffer screen;
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    const vt::Cell x_cell = screen.getCell(0u, 0u);
    EXPECT_EQ(x_cell.getCodepoint(), U'X');
    EXPECT_TRUE(x_cell.getStyle().isBold());
    EXPECT_TRUE(x_cell.getStyle().isItalic());
    EXPECT_TRUE(x_cell.getStyle().isUnderlined());
    EXPECT_EQ(x_cell.getStyle().getForeground().getRgb(), (vt::Rgb {80u, 200u, 255u}));
    EXPECT_EQ(x_cell.getStyle().getBackground().getRgb(), (vt::Rgb {10u, 20u, 30u}));

    const vt::Cell bce_cell = screen.getCell(0u, 5u);
    EXPECT_EQ(bce_cell.getCodepoint(), U' ');
    EXPECT_EQ(bce_cell.getStyle().getBackground().getIndex(), 208u);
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
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U' ');
    EXPECT_FALSE(screen.getCell(0u, 0u).isWideLead());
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
    ASSERT_TRUE(term.readScreen(live, 0u).value_or(false));
    EXPECT_EQ(live.getScrollbackCount(), 6u);
    EXPECT_EQ(trim_right(row_ascii(live, 0u)), "LINE_7");
    EXPECT_EQ(trim_right(row_ascii(live, 3u)), "LINE_10");

    vt::ScreenBuffer scrolled;
    ASSERT_TRUE(term.readScreen(scrolled, 4u).value_or(false));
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
    const std::uint64_t rev_before_sync = term.getRevision();

    term.feed("\x1B[?2026h\x1B[?1049h\x1B[H" "ALT_FRAME_PART1");
    EXPECT_EQ(term.getRevision(), rev_before_sync);
    term.feed("_PART2\x1B[?2026l");
    EXPECT_GT(term.getRevision(), rev_before_sync);

    vt::ScreenBuffer screen;
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_TRUE(screen.isAlternateScreen());
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "ALT_FRAME_PART1_PART");

    term.feed("\x1B[?1049l");
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_FALSE(screen.isAlternateScreen());
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "PRIMARY_LINE");
    EXPECT_EQ(screen.getCursor().getCol(), 12u);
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

    std::array<char, 512> buf {};
    const std::size_t n = term.readReplies(buf);
    const std::string replies {buf.data(), n};
    EXPECT_NE(replies.find("\x1B[3;7R"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?2026;2$y"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B]10;rgb:e0e0/e4e4/eaea\x1B\\"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B]11;rgb:1212/1616/1e1e\x1B\\"), std::string::npos) << replies;
    EXPECT_NE(replies.find("\x1B[?1u"), std::string::npos) << replies;
    EXPECT_GT(reply_wake.m_count.load(std::memory_order_relaxed), 0u);

    vt::ScreenBuffer screen;
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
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

    EXPECT_EQ(term.encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModFlags::eNone}), "\r");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModFlags::eShift}), "\x1B[13;2u");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eTab, 0u, vt::KeyModFlags::eShift}), "\x1B[Z");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eUp, 0u, vt::KeyModFlags::eNone}), "\x1B[A");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eCharacter, U'c', vt::KeyModFlags::eControl}), "\x03");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eLeft, 0u, vt::KeyModFlags::eControl}), "\x1B[1;5D");

    term.feed("\x1B[?1h\x1B[?2004h\x1B[?1000h\x1B[?1006h\x1B[?1004h");
    EXPECT_EQ(term.encodeKey({vt::KeyCode::eUp, 0u, vt::KeyModFlags::eNone}), "\x1BOA");

    std::pmr::string pasted;
    ASSERT_EQ(term.encodePaste("a\r\nb\x1B[201~c", pasted), std::error_code {});
    EXPECT_EQ(pasted, "\x1B[200~a\nb" "c\x1B[201~");
    EXPECT_EQ(term.encodeMouse({vt::MouseEventKind::ePress, vt::MouseButton::eLeft, 4u, 9u, vt::KeyModFlags::eNone}), "\x1B[<0;10;5M");
    EXPECT_EQ(term.encodeMouse({vt::MouseEventKind::eRelease, vt::MouseButton::eLeft, 4u, 9u, vt::KeyModFlags::eNone}), "\x1B[<0;10;5m");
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
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_EQ(screen.getCols(), 3u);
    EXPECT_EQ(screen.getCell(0u, 0u).getCodepoint(), U'A');
    EXPECT_EQ(screen.getCell(0u, 1u).getCodepoint(), U'B');
    EXPECT_EQ(screen.getCell(0u, 2u).getCodepoint(), U' ');
    EXPECT_FALSE(screen.getCell(0u, 2u).isWideLead());

    ASSERT_EQ(term.resize({12u, 6u}), std::error_code {});
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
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
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_EQ(screen.getScrollbackCount(), 2u);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "R2");
    EXPECT_EQ(trim_right(row_ascii(screen, 3u)), "PROMPT>");
    EXPECT_EQ(screen.getCursor().getRow(), 3u);

    ASSERT_EQ(term.resize({20u, 6u}), std::error_code {});
    ASSERT_TRUE(term.readScreen(screen).value_or(false));
    EXPECT_EQ(screen.getScrollbackCount(), 0u);
    EXPECT_EQ(trim_right(row_ascii(screen, 0u)), "R0");
    EXPECT_EQ(trim_right(row_ascii(screen, 5u)), "PROMPT>");
    EXPECT_EQ(screen.getCursor().getRow(), 5u);
}
