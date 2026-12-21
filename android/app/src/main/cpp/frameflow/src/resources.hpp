#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace frameflow::detail {

// Accept only the supported Vulkan resource DLL. The executable is never loaded.
std::array<std::vector<uint32_t>, 26> loadShaders(
    const std::vector<uint8_t>& dll, bool fp16, bool performance);

} // namespace frameflow::detail
