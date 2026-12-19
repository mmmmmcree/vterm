#pragma once

#include <vterm/config/macros.h>
#include <vterm/declarations/structs.h>
#include <vterm/export.h>

#include <concepts>
#include <cstddef>
#include <limits>
#include <type_traits>

LCF_VTERM_EXPORT
namespace lcf::vterm {

class ScreenBuffer;
class VirtualTerminal;
class VirtualTerminalOptions;

} // namespace lcf::vterm

LCF_VTERM_EXPORT
namespace lcf::vterm::utils {

template <typename Value>
requires std::is_object_v<Value>
    and (not std::same_as<std::remove_cv_t<Value>, VirtualTerminal>)
    and (not std::same_as<std::remove_cv_t<Value>, ScreenBuffer>)
constexpr StorageRequirements storage_requirements_of(std::size_t count = 1) noexcept
{
    if (not count) { return {}; }
    constexpr std::size_t k_max_size = std::numeric_limits<std::size_t>::max();
    if (count > k_max_size / sizeof(Value)) { return {k_max_size, alignof(Value)}; }
    return {sizeof(Value) * count, alignof(Value)};
}

namespace details {

LCF_VTERM_API StorageRequirements virtual_terminal_storage_requirements(const VirtualTerminalOptions & options) noexcept;
LCF_VTERM_API StorageRequirements screen_buffer_storage_requirements(ScreenBufferCapacity capacity) noexcept;

constexpr StorageRequirements container_overhead(std::size_t count) noexcept
{
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
    // MSVC allocates a two-pointer iterator proxy per container, even when empty.
    return storage_requirements_of<void *>(2u * count);
#else
    (void)count;
    return {};
#endif
}

} // namespace details

template <typename Target>
requires std::same_as<std::remove_cv_t<Target>, VirtualTerminal>
inline StorageRequirements storage_requirements_of(const VirtualTerminalOptions & options) noexcept
{ return details::virtual_terminal_storage_requirements(options); }

template <typename Target>
requires std::same_as<std::remove_cv_t<Target>, ScreenBuffer>
inline StorageRequirements storage_requirements_of(ScreenBufferCapacity capacity) noexcept
{ return details::screen_buffer_storage_requirements(capacity); }

} // namespace lcf::vterm::utils
