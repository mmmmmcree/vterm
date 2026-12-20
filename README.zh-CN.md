# lcf::vterm

零第三方依赖、零系统 API 的 C++23 无头虚拟终端仿真核心库（`LCFVterm::vterm`，模块 `lcf.vterm`），提供 VT500/xterm 解析、2D 字符网格与回滚历史管理、渲染器无关的只读快照和终端输入编码。

## 核心特性

- **纯 C++23、零 OS 依赖、零内部线程**：仅处理字节流输入（`feed()`）与快照/拉取式回复输出（`readReplies(span)` + `EWakeTargetKind::Reply`），可与 `lcf::pty`、SSH 或任意远端流无缝组合，全平台行为完全一致。
- **完整的现代 TUI 兼容**：支持流式 UTF-8、中文/全角双宽字符、DEC 盒绘制字符集、延迟自动换行、16/256/TrueColor SGR（含冒号子参数）、BCE 背景擦除、滚动区（`DECSTBM`）、备用屏（`?1049h/l`）、同步更新防闪烁（`?2026h/l` + `DECRQM`）、`OSC 0/2/10/11` 标题与深浅色主题查询、真实光标位置回报（`CSI 6n`）、完整 `ESC c`（RIS）复位与 Kitty 键盘协议栈。
- **PMR 预算与无锁 2D 快照**：通过 `ScreenBuffer` 与返回 `std::expected<EReadStatus, std::error_code>` 的 `readScreen(buffer, scroll_offset)` 导出任意滚动偏移的 2D 网格快照并支持选区文本提取（`extractText`），使用 `utils::storage_requirements_of<VirtualTerminal>(options)` 与 `utils::storage_requirements_of<ScreenBuffer>(capacity)` 计算精确 PMR 预算。
- **状态感知输入编码**：支持方向键/功能键/修饰键、`Shift+Enter`、`Shift+Tab`、防注入括号粘贴（`?2004h`）、SGR/X10 鼠标追踪（`?1006h`）与焦点上报（`?1004h`）。

## 构建与测试

```bash
cmake --preset clang-modules
cmake --build --preset clang-modules-debug --target vterm vterm_examples vterm_sandbox
ctest --preset clang-modules-debug --output-on-failure
```
