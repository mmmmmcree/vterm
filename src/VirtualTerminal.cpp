#include <vterm/VirtualTerminal.h>
#include <vterm/error.h>
#include <vterm/utils/storage.h>

#include "internal/VirtualTerminalImpl.h"

#include <exception>
#include <memory>
#include <memory_resource>

namespace lcf::vterm::utils {

void unique_handle_traits<vterm::details::VirtualTerminalImpl *>::destroy(vterm::details::VirtualTerminalImpl * impl_p) noexcept
{
    std::pmr::polymorphic_allocator<vterm::details::VirtualTerminalImpl> allocator {std::addressof(impl_p->getMemoryResource())};
    allocator.delete_object(impl_p);
}

namespace details {

StorageRequirements virtual_terminal_storage_requirements(const VirtualTerminalOptions & options) noexcept
{
    if (not vterm::details::has_valid_options(options)) { return {}; }
    return storage_requirements_of<vterm::details::VirtualTerminalImpl>() +
        vterm::details::ScreenGrid::storage_requirements(
            options.getEffectiveMaxSize(), options.getMaxScrollbackLines(), options.getScrollbackCellCapacity()) +
        vterm::details::ReplyRing::storage_requirements(options.getReplyBufferBytes()) +
        container_overhead(2u) +
        storage_requirements_of<char>(config::k_default_title_max_bytes + vterm::details::k_title_storage_slack) +
        storage_requirements_of<char>(config::k_default_working_directory_max_bytes + vterm::details::k_title_storage_slack);
}

} // namespace details

} // namespace lcf::vterm::utils

namespace lcf::vterm {

void VirtualTerminal::feed(std::string_view utf8_vt_bytes) noexcept
{
    if (not m_impl_uh) { return; }
    m_impl_uh->feed(utf8_vt_bytes);
}

std::error_code VirtualTerminal::resize(TerminalSize size) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::invalid_argument); }
    return m_impl_uh->resize(size);
}

std::error_code VirtualTerminal::resizeAndFeed(TerminalSize size, std::string_view utf8_vt_bytes) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::invalid_argument); }
    return m_impl_uh->resizeAndFeed(size, utf8_vt_bytes);
}

void VirtualTerminal::reset() noexcept
{
    if (not m_impl_uh) { return; }
    m_impl_uh->reset();
}

void VirtualTerminal::clearScrollback() noexcept
{
    if (not m_impl_uh) { return; }
    m_impl_uh->clearScrollback();
}

void VirtualTerminal::flushSynchronizedOutput() noexcept
{
    if (not m_impl_uh) { return; }
    m_impl_uh->flushSynchronizedOutput();
}

void VirtualTerminal::setWakeTarget(EWakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept
{
    if (not m_impl_uh) { return; }
    m_impl_uh->setWakeTarget(wake_target_kind, wake_target);
}

std::size_t VirtualTerminal::readReplies(std::span<char> dest) noexcept
{
    if (not m_impl_uh) { return 0u; }
    return m_impl_uh->readReplies(dest);
}

EncodedInput VirtualTerminal::encodeKey(KeyEvent event) const noexcept
{
    if (not m_impl_uh) { return {}; }
    return m_impl_uh->encodeKey(event);
}

std::error_code VirtualTerminal::encodePaste(std::string_view utf8_text, std::pmr::string & out) const noexcept
{
    if (not m_impl_uh) {
        out.clear();
        return make_error_code(errc::invalid_argument);
    }
    return m_impl_uh->encodePaste(utf8_text, out);
}

EncodedInput VirtualTerminal::encodeMouse(MouseEvent event) const noexcept
{
    if (not m_impl_uh) { return {}; }
    return m_impl_uh->encodeMouse(event);
}

EncodedInput VirtualTerminal::encodeFocus(bool focused) const noexcept
{
    if (not m_impl_uh) { return {}; }
    return m_impl_uh->encodeFocus(focused);
}

TerminalSnapshot VirtualTerminal::getSnapshot() const noexcept
{
    if (not m_impl_uh) { return {}; }
    return m_impl_uh->getSnapshot();
}

std::string VirtualTerminal::copyWorkingDirectory() const
{
    if (not m_impl_uh) { return {}; }
    return m_impl_uh->copyWorkingDirectory();
}

ScreenBufferCapacity VirtualTerminal::getScreenBufferCapacity() const noexcept
{
    if (not m_impl_uh) { return {}; }
    return m_impl_uh->getScreenBufferCapacity();
}

std::expected<EReadStatus, std::error_code> VirtualTerminal::readScreen(ScreenBuffer & target, std::size_t scroll_offset) const noexcept
{
    if (not m_impl_uh) { return std::unexpected(make_error_code(errc::invalid_argument)); }
    return m_impl_uh->readScreen(target, scroll_offset);
}

std::expected<VirtualTerminal, std::error_code> make_virtual_terminal(const VirtualTerminalOptions & options) noexcept
{
    if (not details::has_valid_options(options)) { return std::unexpected(make_error_code(errc::invalid_argument)); }
    VirtualTerminal terminal;
    auto & resource = options.getMemoryResource();
    try {
        std::pmr::polymorphic_allocator<details::VirtualTerminalImpl> allocator {std::addressof(resource)};
        terminal.m_impl_uh.reset(allocator.new_object<details::VirtualTerminalImpl>(resource, options));
    } catch (const std::exception &) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
    return terminal;
}

} // namespace lcf::vterm
