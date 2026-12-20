// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>
#include <picosha2.h>
#include <dxbc_module.h>
namespace fg4 {
struct Shader {
    std::vector<uint32_t> spirv;
    std::vector<uint32_t> bindings;
    uint32_t x = 0, y = 0, z = 0;
    void compile(const uint8_t* data, size_t length, bool compat11, bool mixed) {
        dxvk::DxbcReader reader(reinterpret_cast<const char*>(data), length);
        dxvk::DxbcModule shader(reader);
        dxvk::DxbcModuleInfo info{};
        info.spirvMinor = compat11 ? 4 : 5;
        info.mixedWeightDots = mixed;
        auto result = shader.compile(info, "CS");
        if (shader.icbInfo().size || result.dwords() < 5 || result.data()[1] != (compat11 ? 0x10400u : 0x10500u))
            throw std::runtime_error("Unexpected DXBC conversion");
        spirv.assign(result.data(), result.data() + result.dwords());
        for (size_t i = 5; i < spirv.size();) {
            auto op = spirv[i] & 65535u, n = spirv[i] >> 16;
            if (!n || n > spirv.size() - i)
                throw std::runtime_error("Invalid SPIR-V");
            if (op == 71 && n == 4 && spirv[i + 2] == 33) {
                auto& b = spirv[i + 3];
                // Compact the DXVK compute stage's constant, sampler, SRV and UAV ranges.
                if (b == 800)
                    b = 0;
                else if (b >= 816 && b <= 817)
                    b = b - 816 + 1;
                else if (b >= 832 && b < 845)
                    b = b - 832 + 3;
                else if (b >= 1088 && b < 1096)
                    b = b - 1088 + 16;
                else
                    throw std::runtime_error("Unsupported binding " + std::to_string(b));
                bindings.push_back(b);
            }
            if (op == 16 && n == 6 && spirv[i + 2] == 17) {
                x = spirv[i + 3];
                y = spirv[i + 4];
                z = spirv[i + 5];
            }
            i += n;
        }
        if (!x || !y || !z || bindings.empty())
            throw std::runtime_error("Missing compute metadata");
    }
};
struct Module {
    // Only consume the supported owner's Windows PE as data. No LoadLibrary,
    // shader cache, executable mapping or network access.
    const std::vector<uint8_t>& file;
    size_t base = 0;
    uint32_t rva = 0;
    void require(bool b) const {
        if (!b)
            throw std::runtime_error("Invalid Lossless.dll resources");
    }
    uint32_t u32(size_t off) const {
        require(off <= file.size() - 4);
        auto p = file.data() + off;
        return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }
    uint32_t u16(size_t off) const { return u32(off) & 65535u; }
    size_t find(size_t dir, unsigned id, bool sub) const {
        size_t count = u16(dir + 12) + u16(dir + 14);
        for (size_t k = 0; k < count; ++k) {
            auto entry = dir + 16 + 8 * k;
            if (u32(entry) != id)
                continue;
            auto ptr = u32(entry + 4);
            require(bool(ptr >> 31) == sub);
            return base + (ptr & 0x7fffffffu);
        }
        throw std::runtime_error("Missing model resource " + std::to_string(id));
    }
    static bool matches(const std::vector<uint8_t>& bytes) {
        return bytes.size() == 6267904 && picosha2::hash256_hex_string(bytes) ==
            "91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540";
    }
    explicit Module(const std::vector<uint8_t>& bytes) : file(bytes) {
        if (!matches(file)) throw std::runtime_error("Expected Lossless.dll from Steam build 27515791");
        auto pe = u32(60);
        require(u16(0) == 0x5a4d && u32(pe) == 0x4550 && u16(pe + 24) == 0x20b);
        rva = u32(pe + 24 + 128);
        size_t first = pe + 24 + u16(pe + 20);
        for (unsigned s = 0; s < u16(pe + 6); s++) {
            auto o = first + s * 40;
            if (rva >= u32(o + 12) && rva - u32(o + 12) < u32(o + 16)) {
                base = u32(o + 20) + size_t(rva - u32(o + 12));
                break;
            }
        }
        require(base != 0);
    }
    Shader get(int resource, bool compat11, bool mixed = false) const {
        auto entry = find(find(find(base, 10, true), resource, true), 1033, false);
        auto ptr = u32(entry), len = u32(entry + 4);
        require(ptr >= rva && len >= 32 && len <= 1024 * 1024);
        size_t offset = base + (ptr - rva);
        require(offset <= file.size() - len && u32(offset) == 0x43425844 && u32(offset + 24) == len);
        Shader shader;
        shader.compile(file.data() + offset, len, compat11,
            mixed && ((resource >= 406 && resource <= 409) ||
                      (resource >= 412 && resource <= 414) ||
                      (resource >= 423 && resource <= 425)));
        return shader;
    }
};
} // namespace fg4