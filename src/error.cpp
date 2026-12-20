#include <vterm/error.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace lcf::vterm {

namespace {

constexpr std::array<std::string_view, 3> k_error_messages {{
    "success",
    "invalid argument",
    "virtual terminal memory allocation failed",
}};

class VtermErrorCategory final : public std::error_category
{
public:
    const char * name() const noexcept override { return "lcf.vterm"; }

    std::string message(int value) const override
    {
        if (const auto message_index = static_cast<std::size_t>(value); value >= 0 and message_index < k_error_messages.size()) {
            return std::string {k_error_messages[message_index]};
        }
        return "unknown virtual terminal error";
    }
};

} // namespace

const std::error_category & error_category() noexcept
{
    static const VtermErrorCategory k_category {};
    return k_category;
}

} // namespace lcf::vterm
