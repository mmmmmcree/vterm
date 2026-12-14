#pragma once

#include <vterm/config/macros.h>

#include <concepts>

LCF_VTERM_EXPORT
namespace lcf::vterm {

template <typename T>
concept wakeable_c = requires(T & target) {
    { target.wake() } noexcept -> std::same_as<void>;
};

} // namespace lcf::vterm
