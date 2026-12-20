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
#include <type_traits>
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

    static_assert(std::same_as<std::variant_alternative_t<std::to_underlying(EColorKind::Default), value_t>, std::monostate>);
    static_assert(std::same_as<std::variant_alternative_t<std::to_underlying(EColorKind::Indexed), value_t>, IndexedColor>);
    static_assert(std::same_as<std::variant_alternative_t<std::to_underlying(EColorKind::Rgb), value_t>, Rgb>);
public:
    constexpr ~Color() noexcept = default;
    constexpr Color() noexcept = default;
    constexpr Color(const Color &) noexcept = default;
    constexpr Color(Color &&) noexcept = default;
    constexpr Color & operator=(const Color &) noexcept = default;
    constexpr Color & operator=(Color &&) noexcept = default;
    explicit constexpr Color(value_t value) noexcept
    {
        if (const auto * index_p = std::get_if<IndexedColor>(&value)) {
            m_kind = EColorKind::Indexed;
            m_r = std::to_underlying(*index_p);
        } else if (const auto * rgb_p = std::get_if<Rgb>(&value)) {
            m_kind = EColorKind::Rgb;
            m_r = rgb_p->m_r;
            m_g = rgb_p->m_g;
            m_b = rgb_p->m_b;
        }
    }
    constexpr Color(IndexedColor index) noexcept : m_kind(EColorKind::Indexed), m_r(std::to_underlying(index)) {}
    constexpr Color(Rgb rgb) noexcept : m_kind(EColorKind::Rgb), m_r(rgb.m_r), m_g(rgb.m_g), m_b(rgb.m_b) {}
    constexpr Color(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept : m_kind(EColorKind::Rgb), m_r(r), m_g(g), m_b(b) {}
public:
    constexpr EColorKind getKind() const noexcept { return m_kind; }
    constexpr value_t getValue() const noexcept
    {
        if (m_kind == EColorKind::Indexed) { return IndexedColor {m_r}; }
        if (m_kind == EColorKind::Rgb) { return Rgb {m_r, m_g, m_b}; }
        return std::monostate {};
    }
    constexpr bool isDefault() const noexcept { return m_kind == EColorKind::Default; }
    constexpr bool isIndexed() const noexcept { return m_kind == EColorKind::Indexed; }
    constexpr bool isRgb() const noexcept { return m_kind == EColorKind::Rgb; }
    constexpr std::optional<IndexedColor> getIndex() const noexcept
    {
        if (m_kind == EColorKind::Indexed) { return IndexedColor {m_r}; }
        return std::nullopt;
    }
    constexpr std::optional<Rgb> getRgb() const noexcept
    {
        if (m_kind == EColorKind::Rgb) { return Rgb {m_r, m_g, m_b}; }
        return std::nullopt;
    }
    constexpr bool operator==(const Color &) const noexcept = default;
private:
    EColorKind m_kind = EColorKind::Default;
    std::uint8_t m_r = 0;
    std::uint8_t m_g = 0;
    std::uint8_t m_b = 0;
};

struct TextStyle
{
    constexpr Color getForeground() const noexcept { return m_foreground; }
    constexpr Color getBackground() const noexcept { return m_background; }
    constexpr ETextStyleFlags getFlags() const noexcept { return m_flags; }
    constexpr bool isBold() const noexcept { return utils::has_flags(m_flags, ETextStyleFlags::Bold); }
    constexpr bool isDim() const noexcept { return utils::has_flags(m_flags, ETextStyleFlags::Dim); }
    constexpr bool isItalic() const noexcept { return utils::has_flags(m_flags, ETextStyleFlags::Italic); }
    constexpr bool isUnderlined() const noexcept { return utils::has_flags(m_flags, ETextStyleFlags::Underline); }
    constexpr bool isInverse() const noexcept { return utils::has_flags(m_flags, ETextStyleFlags::Inverse); }
    constexpr bool isHidden() const noexcept { return utils::has_flags(m_flags, ETextStyleFlags::Hidden); }
    constexpr bool isStrikethrough() const noexcept { return utils::has_flags(m_flags, ETextStyleFlags::Strikethrough); }
    constexpr bool operator==(const TextStyle &) const noexcept = default;

    Color m_foreground {};
    Color m_background {};
    ETextStyleFlags m_flags = ETextStyleFlags::None;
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
    static constexpr std::uint32_t k_codepoint_mask = 0x1FFFFFu;
    static constexpr std::uint32_t k_width_shift = 21u;
    static constexpr std::uint32_t k_width_mask = 0x3u;
    static constexpr std::uint32_t k_style_flags_shift = 23u;
    static constexpr std::uint32_t k_style_flags_mask = 0x7Fu;

    static_assert(0x10FFFFu <= k_codepoint_mask);
    static_assert(std::to_underlying(ECellWidthKind::WideTrail) <= k_width_mask);
    static_assert(
        std::to_underlying(
            ETextStyleFlags::Bold | ETextStyleFlags::Dim | ETextStyleFlags::Italic |
            ETextStyleFlags::Underline | ETextStyleFlags::Inverse | ETextStyleFlags::Hidden |
            ETextStyleFlags::Strikethrough) <= k_style_flags_mask);

    static constexpr std::uint32_t pack_codepoint_and_attrs(
        char32_t codepoint, ECellWidthKind width_kind, ETextStyleFlags flags) noexcept
    {
        return (static_cast<std::uint32_t>(codepoint) & k_codepoint_mask)
            | ((static_cast<std::uint32_t>(std::to_underlying(width_kind)) & k_width_mask) << k_width_shift)
            | ((static_cast<std::uint32_t>(std::to_underlying(flags)) & k_style_flags_mask) << k_style_flags_shift);
    }

    constexpr Cell() noexcept = default;
    constexpr Cell(char32_t codepoint, TextStyle style = {}, ECellWidthKind width_kind = ECellWidthKind::Normal) noexcept :
        m_codepoint_and_attrs(pack_codepoint_and_attrs(codepoint, width_kind, style.m_flags)),
        m_foreground(style.m_foreground),
        m_background(style.m_background) {}

    constexpr char32_t getCodepoint() const noexcept { return static_cast<char32_t>(m_codepoint_and_attrs & k_codepoint_mask); }
    constexpr TextStyle getStyle() const noexcept
    {
        return TextStyle {
            .m_foreground = m_foreground,
            .m_background = m_background,
            .m_flags = static_cast<ETextStyleFlags>((m_codepoint_and_attrs >> k_style_flags_shift) & k_style_flags_mask),
        };
    }
    constexpr ECellWidthKind getWidthKind() const noexcept
    {
        return static_cast<ECellWidthKind>((m_codepoint_and_attrs >> k_width_shift) & k_width_mask);
    }
    constexpr bool isWideLead() const noexcept { return this->getWidthKind() == ECellWidthKind::WideLead; }
    constexpr bool isWideTrail() const noexcept { return this->getWidthKind() == ECellWidthKind::WideTrail; }
    constexpr bool isBlank() const noexcept
    {
        return m_codepoint_and_attrs == pack_codepoint_and_attrs(U' ', ECellWidthKind::Normal, ETextStyleFlags::None)
            and m_foreground == Color {} and m_background == Color {};
    }
    constexpr bool operator==(const Cell &) const noexcept = default;

    std::uint32_t m_codepoint_and_attrs = pack_codepoint_and_attrs(U' ', ECellWidthKind::Normal, ETextStyleFlags::None);
    Color m_foreground {};
    Color m_background {};
};

static_assert(std::has_unique_object_representations_v<Color>);
static_assert(std::has_unique_object_representations_v<Cell>);

struct CursorState
{
    constexpr GridPosition getPosition() const noexcept { return m_position; }
    constexpr ECursorShape getShape() const noexcept { return m_shape; }
    constexpr bool isVisible() const noexcept { return m_visible; }
    constexpr bool isBlinking() const noexcept { return m_blinking; }
    constexpr bool operator==(const CursorState &) const noexcept = default;

    GridPosition m_position {};
    ECursorShape m_shape = ECursorShape::Block;
    bool m_visible = true;
    bool m_blinking = true;
};

struct KeyEvent
{
    constexpr EKeyCode getKey() const noexcept { return m_key; }
    constexpr char32_t getCodepoint() const noexcept { return m_codepoint; }
    constexpr EKeyModifierFlags getMods() const noexcept { return m_mods; }
    constexpr bool operator==(const KeyEvent &) const noexcept = default;

    EKeyCode m_key = EKeyCode::Character;
    char32_t m_codepoint = 0;
    EKeyModifierFlags m_mods = EKeyModifierFlags::None;
};

struct MouseEvent
{
    constexpr EMouseEventKind getKind() const noexcept { return m_kind; }
    constexpr EMouseButton getButton() const noexcept { return m_button; }
    constexpr GridPosition getPosition() const noexcept { return m_position; }
    constexpr EKeyModifierFlags getMods() const noexcept { return m_mods; }
    constexpr bool operator==(const MouseEvent &) const noexcept = default;

    EMouseEventKind m_kind = EMouseEventKind::Press;
    EMouseButton m_button = EMouseButton::Left;
    GridPosition m_position {};
    EKeyModifierFlags m_mods = EKeyModifierFlags::None;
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
    constexpr std::size_t getMaxWorkingDirectoryBytes() const noexcept { return m_max_working_directory_bytes; }
    constexpr bool operator==(const ScreenBufferCapacity &) const noexcept = default;

    std::uint16_t m_max_cols = 0;
    std::uint16_t m_max_rows = 0;
    std::size_t m_max_title_bytes = 0;
    std::size_t m_max_working_directory_bytes = 0;
};

struct TerminalSnapshot
{
    constexpr std::uint64_t getRevision() const noexcept { return m_revision; }
    constexpr TerminalSize getSize() const noexcept { return m_size; }
    constexpr CursorState getCursor() const noexcept { return m_cursor; }
    constexpr std::size_t getScrollbackCount() const noexcept { return m_scrollback_count; }
    constexpr std::size_t getPendingReplyBytes() const noexcept { return m_pending_reply_bytes; }
    constexpr std::uint64_t getBellCount() const noexcept { return m_bell_count; }
    constexpr ETerminalModeFlags getModes() const noexcept { return m_modes; }
    constexpr EMouseTrackingMode getMouseMode() const noexcept { return m_mouse_mode; }
    constexpr std::uint32_t getKittyKeyboardFlags() const noexcept { return m_kitty_keyboard_flags; }
    constexpr bool operator==(const TerminalSnapshot &) const noexcept = default;

    std::uint64_t m_revision = 0;
    TerminalSize m_size {};
    CursorState m_cursor {};
    std::size_t m_scrollback_count = 0;
    std::size_t m_pending_reply_bytes = 0;
    std::uint64_t m_bell_count = 0;
    ETerminalModeFlags m_modes = ETerminalModeFlags::None;
    EMouseTrackingMode m_mouse_mode = EMouseTrackingMode::None;
    std::uint32_t m_kitty_keyboard_flags = 0;
};

struct StorageRequirements
{
    constexpr StorageRequirements & operator+=(StorageRequirements right) noexcept
    {
        if (right.m_size_bytes == 0u) { return *this; }
        constexpr std::size_t k_max_size = std::numeric_limits<std::size_t>::max();
        const std::size_t alignment = std::max(right.m_alignment, std::size_t {1u});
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
