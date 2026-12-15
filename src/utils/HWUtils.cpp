#include <symfind/utils/HWUtils.h>

#include <algorithm>
#include <limits>
#include <thread>

namespace SymFind
{

std::uint16_t get_hardware_concurrency() noexcept
{
    return static_cast<std::uint16_t>(
        std::clamp(std::thread::hardware_concurrency(), 1U,
                   static_cast<unsigned>(std::numeric_limits<std::uint16_t>::max())));
}

} // namespace SymFind
