# lcf::vterm

Zero-third-party-dependency, zero-OS-API C++23 headless virtual terminal emulator library (`LCFVterm::vterm`, module `lcf.vterm`) providing VT500/xterm parsing, 2D character grid + scrollback management, renderer-agnostic snapshots, and terminal input encoding.

## Features

- **Pure C++23, zero OS dependencies, zero internal threads**: Operates strictly on byte streams (`feed(bytes)` -> 2D screen grid + protocol replies) so it pairs cleanly with `lcf::pty`, SSH, or remote pipes on every platform with identical behavior.
- **VT500 / modern xterm state machine**: Supports streaming multi-byte UTF-8, East Asian double-width characters & DEC Special Graphics, delayed right-margin auto-wrap, 16/256/24-bit TrueColor SGR (including colon subparameters), Background Color Erase (BCE), scroll regions (`DECSTBM`), alternate screen (`?1049h/l`), cursor styles (`DECSCUSR`), Synchronized Output (`?2026h/l` + `DECRQM`), OSC title & theme color queries (`OSC 0/2/10/11`), DSR cursor reports (`CSI 6n`), and Kitty keyboard flag stack (`>u`/`<u`/`?u`).
- **Deterministic PMR memory & lock-free snapshots**: `ScreenBuffer` (`readScreen(buffer, scroll_offset)`) copies the visible viewport or scrollback window with revision-based lock skipping and `extractText(start, end)` selection export. `storage_requirements_of<VirtualTerminal>(options)` and `storage_requirements_of<ScreenBuffer>(capacity)` compute exact PMR budgets.
- **Mode-aware input encoding**: Encodes keys (`DECCKM`, xterm modifiers, `Shift+Enter` / Kitty CSI-u, `Shift+Tab`), UTF-8 text, sanitized Bracketed Paste (`?2004h`), SGR/X10 mouse events (`?1000/?1002/?1003/?1006`), and focus events (`?1004h`).

## Build, Examples & Sandbox

```bash
cmake --preset clang -DLCF_VTERM_USE_MODULES=ON
cmake --build build/clang --config Debug --target vterm vterm_examples vterm_sandbox
cmake --build build/clang --config Debug --target vterm_verify_run
```
