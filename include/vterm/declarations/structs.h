#pragma once

#include <vterm/config/macros.h>
#include <vterm/declarations/enums.h>
#include <vterm/utils/enum_flags.h>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>

LCF_VTERM_EXPORT
namespace lcf::vterm {

struct Rgb
{
    constexpr std::uint8_t getR() const noexcept { return m_r; }
    constexpr std::uint8_t getG() const noexcept { return m_g; }
    constexpr std::uint8_t getB() const noexcept { return m_b; }
    constexpr bool operator==(const Rgb &) const noexcept = default;

    std::uint8_t m_r = 0;
    std::uint8_t m_g = 0;
    std::uint8_t m_b = 0;
};

class Color
{
public:
    using value_t = std::variant<std::monostate, IndexedColor, Rgb>;

    static_assert(std::same_as<std::variant_alternative_t<std::to_underlying(ColorKind::eDefault), value_t>, std::monostate>);
    static_assert(std::same_as<std::variant_alternative_t<std::to_underlying(ColorKind::eIndexed), value_t>, IndexedColor>);
    static_assert(std::same_as<std::variant_alternative_t<std::to_underlying(ColorKind::eRgb), value_t>, Rgb>);
public:
    constexpr ~Color() noexcept = default;
    constexpr Color() noexcept = default;
    constexpr Color(const Color &) noexcept = default;
    constexpr Color(Color &&) noexcept = default;
    constexpr Color & operator=(const Color &) noexcept = default;
    constexpr Color & operator=(Color &&) noexcept = default;
    explicit constexpr Color(value_t value) noexcept : m_value(value) {}
    constexpr Color(IndexedColor index) noexcept : m_value(index) {}
    constexpr Color(Rgb rgb) noexcept : m_value(rgb) {}
    constexpr Color(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept : m_value(Rgb {r, g, b}) {}
public:
    constexpr ColorKind getKind() const noexcept { return static_cast<ColorKind>(m_value.index()); }
    constexpr value_t getValue() const noexcept { return m_value; }
    constexpr bool isDefault() const noexcept { return std::holds_alternative<std::monostate>(m_value); }
    constexpr bool isIndexed() const noexcept { return std::holds_alternative<IndexedColor>(m_value); }
    constexpr bool isRgb() const noexcept { return std::holds_alternative<Rgb>(m_value); }
    constexpr std::optional<IndexedColor> getIndex() const noexcept
    {
        if (const auto * index_p = std::get_if<IndexedColor>(&m_value)) { return *index_p; }
        return std::nullopt;
    }
    constexpr std::optional<Rgb> getRgb() const noexcept
    {
        if (const auto * rgb_p = std::get_if<Rgb>(&m_value)) { return *rgb_p; }
        return std::nullopt;
    }
    constexpr bool operator==(const Color &) const noexcept = default;
private:
    value_t m_value {};
};

struct TextStyle
{
    constexpr Color getForeground() const noexcept { return m_foreground; }
    constexpr Color getBackground() const noexcept { return m_background; }
    constexpr TextStyleFlags getFlags() const noexcept { return m_flags; }
    constexpr bool isBold() const noexcept { return utils::has_flags(m_flags, TextStyleFlags::eBold); }
    constexpr bool isDim() const noexcept { return utils::has_flags(m_flags, TextStyleFlags::eDim); }
    constexpr bool isItalic() const noexcept { return utils::has_flags(m_flags, TextStyleFlags::eItalic); }
    constexpr bool isUnderlined() const noexcept { return utils::has_flags(m_flags, TextStyleFlags::eUnderline); }
    constexpr bool isInverse() const noexcept { return utils::has_flags(m_flags, TextStyleFlags::eInverse); }
    constexpr bool isHidden() const noexcept { return utils::has_flags(m_flags, TextStyleFlags::eHidden); }
    constexpr bool isStrikethrough() const noexcept { return utils::has_flags(m_flags, TextStyleFlags::eStrikethrough); }
    constexpr bool operator==(const TextStyle &) const noexcept = default;

    Color m_foreground {};
    Color m_background {};
    TextStyleFlags m_flags = TextStyleFlags::eNone;
};

struct TerminalSize
{
    constexpr std::uint16_t getCols() const noexcept { return m_cols; }
    constexpr std::uint16_t getRows() const noexcept { return m_rows; }
    constexpr bool isEmpty() const noexcept { return m_cols == 0u or m_rows == 0u; }
    constexpr bool operator==(const TerminalSize &) const noexcept = default;

    std::uint16_t m_cols = 0;
    std::uint16_t m_rows = 0;
};

struct GridPosition
{
    constexpr std::uint16_t getRow() const noexcept { return m_row; }
    constexpr std::uint16_t getCol() const noexcept { return m_col; }
    constexpr bool operator==(const GridPosition &) const noexcept = default;
    constexpr auto operator<=>(const GridPosition &) const noexcept = default;

    std::uint16_t m_row = 0;
    std::uint16_t m_col = 0;
};

struct Cell
{
    constexpr char32_t getCodepoint() const noexcept { return m_codepoint; }
    constexpr TextStyle getStyle() const noexcept { return m_style; }
    constexpr CellWidthKind getWidthKind() const noexcept { return m_width_kind; }
    constexpr bool isWideLead() const noexcept { return m_width_kind == CellWidthKind::eWideLead; }
    constexpr bool isWideTrail() const noexcept { return m_width_kind == CellWidthKind::eWideTrail; }
    constexpr bool isBlank() const noexcept { return m_codepoint == U' ' and m_width_kind == CellWidthKind::eNormal and m_style == TextStyle {}; }
    constexpr bool operator==(const Cell &) const noexcept = default;

    char32_t m_codepoint = U' ';
    TextStyle m_style {};
    CellWidthKind m_width_kind = CellWidthKind::eNormal;
};

struct CursorState
{
    constexpr GridPosition getPosition() const noexcept { return m_position; }
    constexpr CursorShape getShape() const noexcept { return m_shape; }
    constexpr bool isVisible() const noexcept { return m_visible; }
    constexpr bool isBlinking() const noexcept { return m_blinking; }
    constexpr bool operator==(const CursorState &) const noexcept = default;

    GridPosition m_position {};
    CursorShape m_shape = CursorShape::eBlock;
    bool m_visible = true;
    bool m_blinking = true;
};

struct KeyEvent
{
    constexpr KeyCode getKey() const noexcept { return m_key; }
    constexpr char32_t getCodepoint() const noexcept { return m_codepoint; }
    constexpr KeyModifierFlags getMods() const noexcept { return m_mods; }
    constexpr bool operator==(const KeyEvent &) const noexcept = default;

    KeyCode m_key = KeyCode::eCharacter;
    char32_t m_codepoint = 0;
    KeyModifierFlags m_mods = KeyModifierFlags::eNone;
};

struct MouseEvent
{
    constexpr MouseEventKind getKind() const noexcept { return m_kind; }
    constexpr MouseButton getButton() const noexcept { return m_button; }
    constexpr GridPosition getPosition() const noexcept { return m_position; }
    constexpr KeyModifierFlags getMods() const noexcept { return m_mods; }
    constexpr bool operator==(const MouseEvent &) const noexcept = default;

    MouseEventKind m_kind = MouseEventKind::ePress;
    MouseButton m_button = MouseButton::eLeft;
    GridPosition m_position {};
    KeyModifierFlags m_mods = KeyModifierFlags::eNone;
};

struct EncodedInput
{
    static constexpr std::size_t k_capacity = 32u;

    constexpr std::string_view view() const noexcept { return {m_bytes.data(), m_length}; }
    constexpr const char * data() const noexcept { return m_bytes.data(); }
    constexpr std::size_t size() const noexcept { return m_length; }
    constexpr bool isEmpty() const noexcept { return m_length == 0u; }
    constexpr operator std::string_view() const noexcept { return this->view(); }
    constexpr bool operator==(std::string_view other) const noexcept { return this->view() == other; }
    constexpr bool operator==(const EncodedInput & other) const noexcept { return this->view() == other.view(); }

    std::array<char, k_capacity> m_bytes {};
    std::size_t m_length = 0;
};

struct ScreenBufferCapacity
{
    constexpr std::uint16_t getMaxCols() const noexcept { return m_max_cols; }
    constexpr std::uint16_t getMaxRows() const noexcept { return m_max_rows; }
    constexpr std::size_t getMaxTitleBytes() const noexcept { return m_max_title_bytes; }
    constexpr bool operator==(const ScreenBufferCapacity &) const noexcept = default;

    std::uint16_t m_max_cols = 0;
    std::uint16_t m_max_rows = 0;
    std::size_t m_max_title_bytes = 0;
};

struct TerminalSnapshot
{
    constexpr std::uint64_t getRevision() const noexcept { return m_revision; }
    constexpr TerminalSize getSize() const noexcept { return m_size; }
    constexpr CursorState getCursor() const noexcept { return m_cursor; }
    constexpr std::size_t getScrollbackCount() const noexcept { return m_scrollback_count; }
    constexpr std::size_t getPendingReplyBytes() const noexcept { return m_pending_reply_bytes; }
    constexpr std::uint64_t getBellCount() const noexcept { return m_bell_count; }
    constexpr TerminalModeFlags getModes() const noexcept { return m_modes; }
    constexpr MouseTrackingMode getMouseMode() const noexcept { return m_mouse_mode; }
    constexpr std::uint32_t getKittyKeyboardFlags() const noexcept { return m_kitty_keyboard_flags; }
    constexpr bool operator==(const TerminalSnapshot &) const noexcept = default;

    std::uint64_t m_revision = 0;
    TerminalSize m_size {};
    CursorState m_cursor {};
    std::size_t m_scrollback_count = 0;
    std::size_t m_pending_reply_bytes = 0;
    std::uint64_t m_bell_count = 0;
    TerminalModeFlags m_modes = TerminalModeFlags::eNone;
    MouseTrackingMode m_mouse_mode = MouseTrackingMode::eNone;
    std::uint32_t m_kitty_keyboard_flags = 0;
};

struct StorageRequirements
{
    constexpr StorageRequirements & operator+=(StorageRequirements right) noexcept
    {
        if (right.m_size_bytes == 0u) { return *this; }
        constexpr std::size_t k_max_size = std::numeric_limits<std::size_t>::max();
        const std::size_t alignment = std::max<std::size_t>(right.m_alignment, 1u);
        const std::size_t padding = (alignment - m_size_bytes % alignment) % alignment;
        const std::size_t available = k_max_size - m_size_bytes;
        if (padding > available or right.m_size_bytes > available - padding) { m_size_bytes = k_max_size; }
        else { m_size_bytes += padding + right.m_size_bytes; }
        m_alignment = std::max(m_alignment, alignment);
        return *this;
    }
    constexpr std::size_t getSizeBytes() const noexcept { return m_size_bytes; }
    constexpr std::size_t getAlignment() const noexcept { return m_alignment; }
    constexpr bool isEmpty() const noexcept { return m_size_bytes == 0u; }
    constexpr bool operator==(const StorageRequirements &) const noexcept = default;
    friend constexpr StorageRequirements operator+(StorageRequirements left, StorageRequirements right) noexcept
    { return left += right; }

    std::size_t m_size_bytes = 0;
    std::size_t m_alignment = 1;
};

} // namespace lcf::vterm
