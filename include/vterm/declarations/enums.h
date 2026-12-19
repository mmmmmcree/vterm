#pragma once

#include <vterm/config/macros.h>
#include <vterm/utils/enum_flags.h>

#include <concepts>
#include <cstdint>

LCF_VTERM_EXPORT
namespace lcf::vterm {

enum class ReadStatus : std::uint8_t
{
    eUnchanged = 0,
    eUpdated,
};

enum class ColorKind : std::uint8_t
{
    eDefault = 0,
    eIndexed,
    eRgb,
};

enum class IndexedColor : std::uint8_t {};

enum class TextStyleFlags : std::uint8_t
{
    eNone = 0x0u,
    eBold = 0x1u << 0,
    eDim = 0x1u << 1,
    eItalic = 0x1u << 2,
    eUnderline = 0x1u << 3,
    eInverse = 0x1u << 4,
    eHidden = 0x1u << 5,
    eStrikethrough = 0x1u << 6,
};

enum class CellWidthKind : std::uint8_t
{
    eNormal = 0,
    eWideLead,
    eWideTrail,
};

enum class CursorShape : std::uint8_t
{
    eBlock = 0,
    eUnderline,
    eBar,
};

enum class MouseTrackingMode : std::uint8_t
{
    eNone = 0,
    eX10,
    eNormal,
    eButtonEvent,
    eAnyEvent,
};

enum class WakeTargetKind : std::uint8_t
{
    eScreen = 0,
    eReply = 1,
    eBell = 2,
};

enum class TerminalModeFlags : std::uint16_t
{
    eNone = 0x0u,
    eApplicationCursorKeys = 0x1u << 0,
    eAutoWrap = 0x1u << 1,
    eOriginMode = 0x1u << 2,
    eCursorVisible = 0x1u << 3,
    eAlternateScreen = 0x1u << 4,
    eBracketedPaste = 0x1u << 5,
    eFocusReporting = 0x1u << 6,
    eSgrMouse = 0x1u << 7,
    eSynchronizedOutput = 0x1u << 8,
};

enum class KeyCode : std::uint8_t
{
    eCharacter = 0,
    eEnter,
    eTab,
    eBackspace,
    eEscape,
    eUp,
    eDown,
    eLeft,
    eRight,
    eHome,
    eEnd,
    ePageUp,
    ePageDown,
    eInsert,
    eDelete,
    eF1,
    eF2,
    eF3,
    eF4,
    eF5,
    eF6,
    eF7,
    eF8,
    eF9,
    eF10,
    eF11,
    eF12,
};

enum class KeyModifierFlags : std::uint8_t
{
    eNone = 0x0u,
    eShift = 0x1u << 0,
    eAlt = 0x1u << 1,
    eControl = 0x1u << 2,
};

enum class MouseButton : std::uint8_t
{
    eNone = 0,
    eLeft,
    eMiddle,
    eRight,
    eWheelUp,
    eWheelDown,
};

enum class MouseEventKind : std::uint8_t
{
    ePress = 0,
    eRelease,
    eMove,
    eWheel,
};

template <typename Enum>
concept vterm_enum_flags_c =
    std::same_as<Enum, TextStyleFlags> or std::same_as<Enum, TerminalModeFlags> or std::same_as<Enum, KeyModifierFlags>;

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
