#include <vterm/VirtualTerminal.h>

#include <iostream>
#include <memory_resource>
#include <string>

namespace vt = lcf::vterm;

int main()
{
    auto expected = vt::make_virtual_terminal(vt::VirtualTerminalOptions {}.setSize({40u, 8u}));
    if (not expected) {
        std::cerr << "make_virtual_terminal failed: " << expected.error().message() << '\n';
        return 1;
    }
    vt::VirtualTerminal term = std::move(*expected);

    term.feed("\x1B]0;vterm sandbox\x07");
    term.feed("\x1B[1;36mHello lcf::vterm!\x1B[0m\r\n");
    term.feed("中文宽字符 + ╭─╮ OK\r\n");

    vt::ScreenBuffer screen;
    (void)screen.reserve(term.getScreenBufferCapacity());
    if (const auto status = term.readScreen(screen); status and *status == vt::EReadStatus::Updated) {
        std::pmr::string text;
        (void)screen.extractText({0u, 0u}, {2u, 39u}, text);
        std::cout << "Title: " << screen.getTitle() << '\n';
        std::cout << text << '\n';
    }
    return 0;
}
