#include "resources.hpp"

#include <picosha2.h>

#include <cstddef>
#include <stdexcept>

namespace frameflow::detail {
namespace {

// Lossless Scaling, Steam lsfg-vk build 24979361.
constexpr std::size_t dllSize = 2143232;
constexpr char dllHash[] = "d22b2d3f77b31fb7926a08dec2a118c6e83ba6e772fe0f16476abf986c865804";
constexpr uint32_t highBit = 0x80000000u;

void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid lsfg-vk.dll resource layout");
}

// A bounded view avoids unaligned reads, platform PE headers and native packing.
struct Bytes {
    const uint8_t* data;
    std::size_t size;

    Bytes slice(std::size_t offset, std::size_t length) const {
        require(offset <= size && length <= size - offset);
        return {data + offset, length};
    }

    uint16_t u16(std::size_t offset) const {
        const auto* p = slice(offset, 2).data;
        return static_cast<uint16_t>(p[0] | (p[1] << 8));
    }

    uint32_t u32(std::size_t offset) const {
        const auto* p = slice(offset, 4).data;
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
               (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }
};

struct Resources {
    Bytes bytes;
    uint32_t rva;

    // Directory offsets are relative to the resource root. Type and language
    // use numeric IDs. The mipmap kernel alone uses the UTF-16 name "0".
    uint32_t find(uint32_t directory, uint32_t id, bool subdirectory) const {
        const auto header = bytes.slice(directory, 16);
        const std::size_t count = header.u16(12) + header.u16(14);
        const auto entries = bytes.slice(directory + 16, count * 8);
        for (std::size_t i = 0; i < count; ++i) {
            const auto key = entries.u32(i * 8);
            if (key & highBit) {
                if (id != 0) continue;
                const auto name = bytes.slice(key & ~highBit, 4);
                if (name.u16(0) != 1 || name.u16(2) != '0') continue;
            } else if (id == 0 || key != id) {
                continue;
            }
            const auto value = entries.u32(i * 8 + 4);
            require(bool(value & highBit) == subdirectory);
            return value & ~highBit;
        }
        throw std::runtime_error("Missing lsfg-vk.dll resource");
    }

    std::vector<uint32_t> shader(uint32_t type, uint32_t id) const {
        const auto name = find(type, id, true);
        const auto entry = bytes.slice(find(name, 1033, false), 16);
        // Unlike directory offsets, the data entry uses a virtual address.
        const auto address = entry.u32(0);
        const auto size = entry.u32(4);
        require(address >= rva && size >= 20 && size <= 1024 * 1024 && size % 4 == 0);
        const auto code = bytes.slice(address - rva, size);
        require(code.u32(0) == 0x07230203u);
        std::vector<uint32_t> words(size / 4);
        for (std::size_t i = 0; i < words.size(); ++i) words[i] = code.u32(i * 4);
        return words;
    }
};

Resources locate(Bytes file) {
    require(file.u16(0) == 0x5a4d);
    const std::size_t pe = file.u32(0x3c);
    const auto header = file.slice(pe, 24);
    require(header.u32(0) == 0x4550);
    const auto optional = file.slice(pe + 24, header.u16(20));
    // PE32+, data directory index 2 (IMAGE_DIRECTORY_ENTRY_RESOURCE).
    require(optional.u16(0) == 0x20b && optional.u32(108) > 2);
    const auto rva = optional.u32(128);
    const auto size = optional.u32(132);
    const auto sections = file.slice(pe + 24 + optional.size, header.u16(6) * 40);
    for (std::size_t i = 0; i < sections.size; i += 40) {
        const auto base = sections.u32(i + 12);
        const auto rawSize = sections.u32(i + 16);
        if (rva < base || rva - base >= rawSize) continue;
        const auto raw = file.slice(sections.u32(i + 20), rawSize);
        return {raw.slice(rva - base, size), rva};
    }
    throw std::runtime_error("Missing lsfg-vk.dll resource section");
}

} // namespace

std::array<std::vector<uint32_t>, 26> loadShaders(
    const std::vector<uint8_t>& dll, bool fp16, bool performance) {
    if (dll.size() != dllSize || picosha2::hash256_hex_string(dll) != dllHash) {
        throw std::runtime_error("Expected lsfg-vk.dll from Steam build 24979361");
    }
    const auto resources = locate({dll.data(), dll.size()});
    const auto rawData = resources.find(0, 10, true); // RT_RCDATA
    std::array<std::vector<uint32_t>, 26> shaders;
    shaders[0] = resources.shader(rawData, 0);
    shaders[1] = resources.shader(rawData, 1);
    // Each precision supplies two families of 24 kernels. Resource 2 is unused.
    const uint32_t first = 3u + (fp16 ? 48u : 0u) + (performance ? 24u : 0u);
    for (uint32_t i = 0; i < 24; ++i) shaders[i + 2] = resources.shader(rawData, first + i);
    return shaders;
}

} // namespace frameflow::detail
