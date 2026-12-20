#include <vterm/VirtualTerminal.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <format>
#include <iostream>
#include <memory_resource>
#include <string>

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
        .setWakeTarget(vt::EWakeTargetKind::Screen, screen_wakes)
        .setWakeTarget(vt::EWakeTargetKind::Reply, reply_wakes);

    auto expected = vt::make_virtual_terminal(options);
    if (not expected) {
        std::cerr << std::format("make_virtual_terminal failed: {}\n", expected.error().message());
        return 1;
    }
    vt::VirtualTerminal term = std::move(*expected);

    // Demonstrate synchronized frame output, TrueColor SGR, cursor positioning, wide CJK, and DSR query.
    term.feed("\x1B[?2026h");
    term.feed("\x1B]2;lcf::vterm demo\x07");
    term.feed("\x1B]7;file://localhost/workspace/lcf\x07");
    term.feed("\x1B[1;1H\x1B[1;38;2;80;200;255mlcf::vterm\x1B[0m headless VT500 emulator");
    term.feed("\x1B[2;1H中文宽字符与盒绘制: ╭──╮");
    term.feed("\x1B[3;5H\x1B[6n");
    term.feed("\x1B[?2026l");

    std::array<char, 256> reply_buf {};
    const std::size_t reply_bytes = term.readReplies(reply_buf);

    vt::ScreenBuffer screen;
    (void)screen.reserve(term.getScreenBufferCapacity());
    (void)term.readScreen(screen);

    const vt::TerminalSnapshot snap = term.getSnapshot();
    const vt::GridPosition cursor_pos = snap.getCursor().getPosition();
    std::cout << std::format(
        "Title: \"{}\" | CWD: \"{}\" | Size: {}x{} | Cursor: ({},{}) | Screen wakes: {} | Reply wakes: {}\n",
        screen.getTitle(), screen.getWorkingDirectory(), snap.getSize().getCols(), snap.getSize().getRows(), cursor_pos.getRow(), cursor_pos.getCol(),
        screen_wakes.m_count.load(std::memory_order_relaxed), reply_wakes.m_count.load(std::memory_order_relaxed));
    std::pmr::string extracted;
    (void)screen.extractText({0u, 0u}, {2u, 59u}, extracted);
    std::cout << extracted << '\n';
    std::cout << std::format(
        "Encoded Shift+Enter bytes: {} | Pulled reply bytes: {}\n",
        term.encodeKey({vt::EKeyCode::Enter, 0u, vt::EKeyModifierFlags::Shift}).size(), reply_bytes);
    return 0;
}
