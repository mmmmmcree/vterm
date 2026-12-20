#pragma once

#include <vterm/config/macros.h>
#include <vterm/utils/enum_flags.h>

#include <concepts>
#include <cstdint>

LCF_VTERM_EXPORT
namespace lcf::vterm {

enum class EReadStatus : std::uint8_t
{
    Unchanged = 0,
    Updated,
};

enum class EColorKind : std::uint8_t
{
    Default = 0,
    Indexed,
    Rgb,
};

enum class IndexedColor : std::uint8_t {};

enum class ETextStyleFlags : std::uint8_t
{
    None = 0x0u,
    Bold = 0x1u << 0,
    Dim = 0x1u << 1,
    Italic = 0x1u << 2,
    Underline = 0x1u << 3,
    Inverse = 0x1u << 4,
    Hidden = 0x1u << 5,
    Strikethrough = 0x1u << 6,
};

enum class ECellWidthKind : std::uint8_t
{
    Normal = 0,
    WideLead,
    WideTrail,
};

enum class ECursorShape : std::uint8_t
{
    Block = 0,
    Underline,
    Bar,
};

enum class EMouseTrackingMode : std::uint8_t
{
    None = 0,
    X10,
    Normal,
    ButtonEvent,
    AnyEvent,
};

enum class EWakeTargetKind : std::uint8_t
{
    Screen = 0,
    Reply = 1,
    Bell = 2,
};

enum class ETerminalModeFlags : std::uint16_t
{
    None = 0x0u,
    ApplicationCursorKeys = 0x1u << 0,
    AutoWrap = 0x1u << 1,
    OriginMode = 0x1u << 2,
    CursorVisible = 0x1u << 3,
    AlternateScreen = 0x1u << 4,
    BracketedPaste = 0x1u << 5,
    FocusReporting = 0x1u << 6,
    SgrMouse = 0x1u << 7,
    SynchronizedOutput = 0x1u << 8,
};

enum class EKeyCode : std::uint8_t
{
    Character = 0,
    Enter,
    Tab,
    Backspace,
    Escape,
    Up,
    Down,
    Left,
    Right,
    Home,
    End,
    PageUp,
    PageDown,
    Insert,
    Delete,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
};

enum class EKeyModifierFlags : std::uint8_t
{
    None = 0x0u,
    Shift = 0x1u << 0,
    Alt = 0x1u << 1,
    Control = 0x1u << 2,
};

enum class EMouseButton : std::uint8_t
{
    None = 0,
    Left,
    Middle,
    Right,
    WheelUp,
    WheelDown,
};

enum class EMouseEventKind : std::uint8_t
{
    Press = 0,
    Release,
    Move,
    Wheel,
};

template <typename Enum>
concept vterm_enum_flags_c =
    std::same_as<Enum, ETextStyleFlags> or std::same_as<Enum, ETerminalModeFlags> or std::same_as<Enum, EKeyModifierFlags>;

} // namespace lcf::vterm

LCF_VTERM_EXPORT
namespace lcf::vterm::utils {

template <vterm_enum_flags_c Enum>
inline constexpr bool is_enum_flags_v<Enum> = true;

} // namespace lcf::vterm::utils

LCF_VTERM_EXPORT
namespace lcf::vterm {

template <vterm_enum_flags_c Enum> constexpr Enum operator|(Enum lhs, Enum rhs) noexcept { return utils::bit_or(lhs, rhs); }
template <vterm_enum_flags_c Enum> constexpr Enum operator&(Enum lhs, Enum rhs) noexcept { return utils::bit_and(lhs, rhs); }
template <vterm_enum_flags_c Enum> constexpr Enum operator^(Enum lhs, Enum rhs) noexcept { return utils::bit_xor(lhs, rhs); }
template <vterm_enum_flags_c Enum> constexpr Enum operator~(Enum value) noexcept { return utils::bit_not(value); }
template <vterm_enum_flags_c Enum> constexpr Enum & operator|=(Enum & lhs, Enum rhs) noexcept { return lhs = utils::bit_or(lhs, rhs); }
template <vterm_enum_flags_c Enum> constexpr Enum & operator&=(Enum & lhs, Enum rhs) noexcept { return lhs = utils::bit_and(lhs, rhs); }
template <vterm_enum_flags_c Enum> constexpr Enum & operator^=(Enum & lhs, Enum rhs) noexcept { return lhs = utils::bit_xor(lhs, rhs); }

} // namespace lcf::vterm
