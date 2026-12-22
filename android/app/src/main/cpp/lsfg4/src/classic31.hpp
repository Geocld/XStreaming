// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "vk4.hpp"

// Resource and pass order follow the MIT lsfg-vk 3.1 graph at ff1a0f72.
// No DLL is loaded as executable code. All resources stay in memory.
namespace fg4 {
class Classic31 {
    Executor& e;
    Plan& g;
    struct Uniform {
        uint32_t flags[6]{};
        float inverseScale, time, threshold = .5f;
        uint32_t padding[3]{};
    };
    static_assert(sizeof(Uniform) == 48);
    struct Level {
        Ids halfA, halfB, reduced, left, right;
        std::array<Ids, 3> features;
        int motion, fine = -1, residual = -1;
        Extent size;
    };
    std::array<Level, 7> levels;
    Ids mip, beta, betaA, betaB;
    std::array<std::vector<Draw>, 3> prep, interpolation;
    std::array<Draw, 2> mipDraw;
    std::array<std::array<Draw, 3>, 2> result{}, guard{};

    void allocate() {
        g.images.clear();
        g.originals = {g.image(g.screen), g.image(g.screen)};
        for (int i = 0; i < 7; ++i) {
            const Extent size{g.flow.w >> i, g.flow.h >> i};
            mip.push_back(g.image(size, Format::r8));
            auto& l = levels[i];
            l.size = size.half().half();
            l.halfA = g.group(2, size.half());
            l.halfB = g.group(2, size.half());
            l.reduced = g.group(4, l.size);
            for (auto& t : l.features) t = g.group(4, l.size);
            l.left = g.group(4, l.size);
            l.right = g.group(4, l.size);
            l.motion = g.image(l.size, Format::rgba16);
            if (i < 3) {
                l.fine = g.image(l.size, Format::rgba16);
                l.residual = g.image(l.size, Format::rgba16);
            }
        }
        auto full = levels[0].size;
        betaA = g.group(2, full);
        betaB = g.group(2, full);
        for (int i = 0; i < 6; ++i)
            beta.push_back(g.image({full.w >> i, full.h >> i}, Format::r8));
        e.makeImages();
    }

    Draw bind(int resource, Extent size, const Ids& in, const Ids& out, bool white = false,
              int target = 1) {
        const int group = resource == 255 ? 64 : resource == 256 ? 16 : resource == 279 ? 32 : 8;
        return e.bind({401 + resource - 255, size.divided(group, group), in, out},
                      0, target, white, sizeof(Uniform));
    }

    void build(int slot) {
        const int prev = (slot + 2) % 3;
        auto& a = prep[slot];
        for (int i = 0; i < 7; ++i) {
            const Extent half = Extent{g.flow.w >> i, g.flow.h >> i}.half();
            auto& l = levels[i];
            a.push_back(bind(267, half, {mip[i]}, l.halfA));
            a.push_back(bind(268, half, l.halfA, l.halfB));
            a.push_back(bind(269, l.size, l.halfB, l.reduced));
            a.push_back(bind(270, l.size, l.reduced, l.features[slot]));
        }
        const auto& features = levels[0].features;
        const Extent size = levels[0].size;
        a.push_back(bind(275, size, Plan::join(features[(slot + 1) % 3],
                         Plan::join(features[prev], features[slot])), betaA, true));
        a.push_back(bind(276, size, betaA, betaB));
        a.push_back(bind(277, size, betaB, betaA));
        a.push_back(bind(278, size, betaA, betaB));
        a.push_back(bind(279, size, betaB, beta));

        auto& work = interpolation[slot];
        for (int i = 6; i >= 0; --i) {
            auto& l = levels[i];
            const Ids pair = Plan::join(l.features[prev], l.features[slot]);
            const Ids three = Plan::slice(l.left, 0, 3);
            const int coarse = i == 6 ? e.zero : levels[i + 1].motion;
            auto step = [&](int id, const Ids& in, const Ids& out, bool white = false) {
                work.push_back(bind(id, l.size, in, out, white));
            };
            auto refine = [&](int field, int dst, int base) {
                step(257, Plan::join(pair, {field}), three, true);
                step(base, three, l.right);
                step(base + 1, l.right, l.left);
                step(base + 2, l.left, l.right);
                step(base + 3, Plan::join(l.right, {field, beta[std::min(i, 5)]}), {dst});
            };
            refine(coarse, l.motion, 259);
            if (i >= 3) continue;
            const int prior = i == 2 ? e.zero : coarse;
            refine(prior, l.fine, 263);
            const auto left = Plan::slice(l.left, 0, 2);
            const auto right = Plan::slice(l.right, 0, 2);
            step(258, Plan::join(pair, {prior, i == 2 ? e.zero : levels[i + 1].fine}), right, true);
            step(271, right, left);
            step(272, left, right);
            step(273, right, left);
            step(274, Plan::join(left, {i == 2 ? e.zero : levels[i + 1].residual}), {l.residual});
        }
    }

    static void barrier(VkCommandBuffer cb) {
        constexpr auto stages = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_UNIFORM_READ_BIT |
                          VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cb, stages, stages, 0, 1, &b, 0, nullptr, 0, nullptr);
    }

public:
    explicit Classic31(Executor& executor) : e(executor), g(e.graph) {}
    void init(const std::vector<uint8_t>& dll, const std::vector<VkImage>& outputs) {
        if (outputs.empty() || outputs.size() > 6 || outputs.size() % 2)
            throw std::invalid_argument("Invalid Classic output banks");
        e.maxFactor = unsigned(outputs.size() / 2 + 1);
        const Module mod(dll);
        for (int id = 255; id <= 279; ++id) {
            auto shader = mod.get(id, e.props.apiVersion < VK_API_VERSION_1_2);
            e.createKernel(e.shaders[id - 255], shader, id);
        }
        if (e.gpu.edgeGuard) e.makeKernel(mod, 433);
        allocate();
        e.makeConstants(sizeof(Uniform), 2, true);
        e.makeSamplers(true);
        e.makePool(352);
        e.external.push_back(VK_NULL_HANDLE);
        for (auto image : outputs)
            e.external.push_back(e.view(image, VK_FORMAT_R8G8B8A8_UNORM));
        for (int i = 0; i < 3; ++i) build(i);
        for (int bank = 0; bank < 2; ++bank) {
            int cur = g.originals[bank], old = g.originals[1 - bank];
            mipDraw[bank] = bind(255, g.flow, {cur}, mip);
            const auto& l = levels[0];
            for (unsigned i = 0; i < e.maxFactor - 1; ++i) {
                int target = 1 + bank * (e.maxFactor - 1) + i;
                result[bank][i] = bind(256, g.screen, {old, cur, l.motion, l.fine, l.residual},
                                       {Plan::output}, false, target);
                if (e.gpu.edgeGuard)
                    guard[bank][i] = e.bind({433, g.screen.divided(16,16), {old, cur}, {Plan::output}}, 1, target);
            }
        }
    }

    // Six positions cover the two input images and three feature histories.
    // Persist the input on GPU before returning ownership to the decoder.
    void run(VkCommandBuffer cb, int position, bool first, unsigned factor, VkImage input) const {
        const unsigned bank = position % 2, slot = position % 3;
        if (first) e.reset(cb);
        barrier(cb);
        VkImageCopy region{};
        region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.extent = {uint32_t(g.screen.w), uint32_t(g.screen.h), 1};
        vkCmdCopyImage(cb, input, VK_IMAGE_LAYOUT_GENERAL, e.images[g.originals[bank]].image,
                       VK_IMAGE_LAYOUT_GENERAL, 1, &region);
        auto draw = [&](const Draw& d) {
            const auto& k = e.shaders.at(d.id - 401);
            barrier(cb);
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, k.pipeline);
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, k.layout, 0, 1, &d.set, 0, nullptr);
            vkCmdDispatch(cb, d.groups.w, d.groups.h, 1);
        };
        auto time = [&](float t) {
            barrier(cb);
            const Uniform data{{}, 1.f / g.scale, t};
            vkCmdUpdateBuffer(cb, e.constants, 0, sizeof(data), &data);
        };
        time(0.f);
        draw(mipDraw[bank]);
        time(.5f);
        for (const auto& d : prep[slot]) draw(d);
        for (unsigned phase = 1; phase < factor; ++phase) {
            const float t = float(phase) / factor;
            time(t);
            for (const auto& d : interpolation[slot]) draw(d);
            draw(result[bank][phase - 1]);
            if (e.gpu.edgeGuard) {
                const Params params{0, 0, 0, 0, 1.f / g.scale, t};
                vkCmdUpdateBuffer(cb, e.constants, e.stride, sizeof(params), &params);
                draw(guard[bank][phase - 1]);
            }
        }
    }
};
} // namespace fg4
