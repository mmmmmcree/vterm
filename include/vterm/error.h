#pragma once

#include <vterm/config/macros.h>
#include <vterm/export.h>

#include <system_error>
#include <type_traits>
#include <utility>

LCF_VTERM_EXPORT
namespace lcf::vterm {

enum class errc : int
{
    ok = 0,
    invalid_argument,
    allocation_failed,
    capacity_exceeded,
};

LCF_VTERM_API const std::error_category & vterm_category() noexcept;

inline std::error_code make_error_code(errc code) noexcept
{ return {std::to_underlying(code), vterm_category()}; }

} // namespace lcf::vterm

template <>
struct std::is_error_code_enum<lcf::vterm::errc> : std::true_type {};
