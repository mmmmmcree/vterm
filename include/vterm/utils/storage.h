#pragma once

#include <vterm/config/macros.h>
#include <vterm/declarations/structs.h>
#include <vterm/export.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

LCF_VTERM_EXPORT
namespace lcf::vterm {

class ScreenBuffer;
class VirtualTerminal;
class VirtualTerminalOptions;

constexpr StorageRequirements operator+(StorageRequirements left, StorageRequirements right) noexcept { return left += right; }

template <typename Value>
requires std::is_object_v<Value> and (not std::same_as<std::remove_cv_t<Value>, VirtualTerminal>) and
    (not std::same_as<std::remove_cv_t<Value>, ScreenBuffer>)
constexpr StorageRequirements storage_requirements_of(std::size_t count = 1) noexcept
{
    if (not count) { return {}; }
    if (count > SIZE_MAX / sizeof(Value)) { return {SIZE_MAX, alignof(Value)}; }
    return {sizeof(Value) * count, alignof(Value)};
}

template <typename Target>
requires std::same_as<Target, VirtualTerminal>
StorageRequirements storage_requirements_of(const VirtualTerminalOptions & options) noexcept;

template <typename Target>
requires std::same_as<Target, ScreenBuffer>
StorageRequirements storage_requirements_of(ScreenBufferCapacity capacity) noexcept;

template <>
LCF_VTERM_API StorageRequirements storage_requirements_of<VirtualTerminal>(const VirtualTerminalOptions & options) noexcept;

template <>
LCF_VTERM_API StorageRequirements storage_requirements_of<ScreenBuffer>(ScreenBufferCapacity capacity) noexcept;

namespace details {

constexpr StorageRequirements container_overhead(std::size_t count) noexcept
{
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
    return storage_requirements_of<void *>(2u * count);
#else
    (void)count;
    return {};
#endif
}

} // namespace details

} // namespace lcf::vterm
