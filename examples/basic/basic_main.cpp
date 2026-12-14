#include <vterm/VirtualTerminal.h>
#include <vterm/utils/color.h>

#include <atomic>
#include <cstddef>
#include <format>
#include <iostream>
#include <string>
#include <string_view>

namespace vt = lcf::vterm;

namespace {

struct WakeCounter
{
    void wake() noexcept { m_count.fetch_add(1u, std::memory_order_relaxed); }

    std::atomic<std::size_t> m_count {0u};
};

static_assert(vt::wakeable_c<WakeCounter>);

} // namespace

int main()
{
    WakeCounter screen_wakes {};
    WakeCounter reply_wakes {};

    vt::VirtualTerminalOptions options;
    options
        .setSize({60u, 10u})
        .setWakeTarget(vt::WakeTargetKind::eScreen, screen_wakes)
        .setWakeTarget(vt::WakeTargetKind::eReply, reply_wakes);

    auto expected = vt::make_virtual_terminal(options);
    if (not expected) {
        std::cerr << std::format("make_virtual_terminal failed: {}\n", expected.error().message());
        return 1;
    }
    vt::VirtualTerminal term = std::move(*expected);

    std::string replies;
    term.setReplyCallback([&replies](std::string_view reply) { replies.append(reply); });

    // Demonstrate synchronized frame output, TrueColor SGR, cursor positioning, wide CJK, and DSR query.
    term.feed("\x1B[?2026h");
    term.feed("\x1B]2;lcf::vterm demo\x07");
    term.feed("\x1B[1;1H\x1B[1;38;2;80;200;255mlcf::vterm\x1B[0m headless VT500 emulator");
    term.feed("\x1B[2;1H中文宽字符与盒绘制: ╭──╮");
    term.feed("\x1B[3;5H\x1B[6n");
    term.feed("\x1B[?2026l");

    vt::ScreenBuffer screen;
    (void)screen.reserve(term.getScreenBufferCapacity());
    (void)term.readScreen(screen);

    const vt::TerminalSnapshot snap = term.getSnapshot();
    std::cout << std::format(
        "Title: \"{}\" | Size: {}x{} | Cursor: ({},{}) | Screen wakes: {} | Reply wakes: {}\n",
        screen.getTitle(),
        snap.getSize().getCols(),
        snap.getSize().getRows(),
        snap.getCursor().getRow(),
        snap.getCursor().getCol(),
        screen_wakes.m_count.load(std::memory_order_relaxed),
        reply_wakes.m_count.load(std::memory_order_relaxed));
    std::pmr::string extracted;
    (void)screen.extractText({0u, 0u}, {2u, 59u}, extracted);
    std::cout << extracted << '\n';
    std::cout << std::format("Encoded Shift+Enter bytes: {} | Captured reply bytes: {}\n",
        term.encodeKey({vt::KeyCode::eEnter, 0u, vt::KeyModFlags::eShift}).size(),
        replies.size());
    return 0;
}
