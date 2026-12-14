#include <vterm/error.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace lcf::vterm {

namespace {

constexpr std::array<std::string_view, 4> k_error_messages {{
    "success",
    "invalid argument",
    "virtual terminal memory allocation failed",
    "virtual terminal buffer capacity exceeded",
}};

class VtermErrorCategory final : public std::error_category
{
public:
    const char * name() const noexcept override { return "lcf.vterm"; }

    std::string message(int value) const override
    {
        if (value >= 0 and static_cast<std::size_t>(value) < k_error_messages.size()) {
            return std::string {k_error_messages[static_cast<std::size_t>(value)]};
        }
        return "unknown virtual terminal error";
    }
};

} // namespace

const std::error_category & vterm_category() noexcept
{
    static const VtermErrorCategory k_category {};
    return k_category;
}

} // namespace lcf::vterm
