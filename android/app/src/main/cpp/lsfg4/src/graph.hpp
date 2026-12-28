// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace fg4 {
using Ids = std::vector<int>;
enum class Format { rgba8, rgba16, rg16, r16, r8 };
struct Extent {
    int w, h;
    Extent divided(int x, int y) const { return {(w + x - 1) / x, (h + y - 1) / y}; }
    Extent half() const { return divided(2, 2); }
};
struct Image {
    Extent size;
    Format format;
};
struct Pass {
    int id;
    Extent groups;
    Ids in, out;
};
struct Plan {
    Extent screen, flow;
    float scale;
    int levels = 0;
    bool mask;
    std::vector<Image> images;
    std::vector<Pass> steps;
    size_t prepareEnd{}, synthBegin{};
    // Synchronization may be coalesced inside, but never across, these sections.
    std::vector<size_t> sectionEnds;
    std::array<size_t, 4> flowStarts{}; // coarse group, then levels 2, 1, 0
    bool pairedFlow = false;
    // Two frame banks persist across calls. Workspaces are reused between scales.
    static constexpr int source = -2, output = -3;
    struct Level {
        int raw;
        std::array<Ids, 2> features;
        Ids scratch, mv, fine, a, b;
    };
    std::vector<Level> pyramid;
    std::array<int, 2> originals;
    std::array<Ids, 2> heads;
    Ids maskData, mixed;

    int image(Extent s, Format f = Format::rgba8) {
        int id = (int)images.size();
        images.push_back({s, f});
        return id;
    }
    Ids group(int count, Extent size, Format f = Format::rgba8) {
        Ids ids;
        for (int i = 0; i < count; i++)
            ids.push_back(image(size, f));
        return ids;
    }
    static Ids slice(const Ids& ids, int start, int length) {
        return {ids.begin() + start, ids.begin() + start + length};
    }
    static Ids join(Ids x, const Ids& y) {
        x.insert(x.end(), y.begin(), y.end());
        return x;
    }
    Plan(Extent size, float fraction, bool useMask) : screen(size), flow{}, scale(fraction), mask(useMask) {
        if (!(fraction >= 0.25f && fraction <= 1.f) || std::min(size.w, size.h) < 128 ||
            std::max(size.w, size.h) > 4096)
            throw std::invalid_argument("Unsupported frame size or flow scale");
        flow = {int(std::round(size.w * fraction)), int(std::round(size.h * fraction))};
        if (std::min(flow.w, flow.h) < 128)
            throw std::invalid_argument("Unsupported flow resolution");
        // Leave at least two texels on the shorter axis at the coarsest level.
        for (levels = 3; levels < 10 && std::min(flow.w, flow.h) > (1 << (levels + 2)); ++levels) {
        }
        originals = {image(size), image(size)};
        const Extent half = flow.half(), quarter = half.half();
        heads = {group(2, half), group(2, half)};
        if (mask)
            maskData = {image(half, Format::r8), image(half, Format::r16)};
        mixed = group(2, quarter, Format::r16);
        auto s = flow;
        for (int i = 0; i < levels; i++) {
            Level l{};
            l.raw = image(s);
            auto q = s.half().half();
            for (auto& bank : l.features)
                bank = group(4, q);
            l.mv = group(2, q, Format::rg16);
            if (i < 3)
                l.fine = group(2, q, Format::rg16);
            l.a = group(2, q, Format::r16);
            l.b = group(2, q, Format::r16);
            pyramid.push_back(l);
            s = s.half();
        }
        s = half;
        pyramid.resize(levels + 2);
        for (int i = 0; i < levels + 2; i++, s = s.half())
            pyramid[i].scratch = group(i == 0 ? 4 : 8, s);
    }
    // A direction needs four images at (i+1) and eight at (i+2).
    // During flow, the upper four (i+1) slots left over from feature extraction
    // are free. Only the smaller (i+2) workspace needs extra allocation.
    void splitFlowScratch() {
        if (pairedFlow) return;
        for (int i = 2; i < levels + 2; ++i) {
            auto& scratch = pyramid[i].scratch;
            scratch = join(scratch, group(8, images.at(scratch.front()).size));
        }
        pairedFlow = true;
    }
    void emit(int kernel, Ids from, Ids to) {
        Extent e = to.at(0) == output ? screen : images.at(to.at(0)).size;
        Extent g = e.divided(8, 4);
        if ((kernel >= 416 && kernel <= 421) || (kernel >= 427 && kernel <= 431))
            g = e.divided(8, 8);
        if (kernel == 401 || kernel == 403)
            g = screen.divided(64, 64);
        if (kernel == 402)
            g = flow.divided(512, 512);
        if (kernel == 404)
            g = screen.divided(16, 16);
        steps.push_back({kernel, g, std::move(from), std::move(to)});
    }
    void build(int cur) {
        if (cur != 0 && cur != 1) throw std::invalid_argument("Invalid history index");
        steps.clear();
        sectionEnds.clear();
        int prev = 1 - cur;
        Ids first{originals[cur]}, tail;
        for (int i = 0; i < levels; i++)
            (i < 7 ? first : tail).push_back(pyramid[i].raw);
        emit(401, {source}, first);
        sectionEnds.push_back(steps.size()); // also the alternate input descriptor
        if (!tail.empty())
            emit(402, {pyramid[6].raw}, tail);
        const auto tmp = [&](int i, int n, int start = 0) { return slice(pyramid.at(i).scratch, start, n); };
        for (int i = levels - 1; i >= 0; i--) {
            auto& l = pyramid[i];
            Ids head = i ? tmp(i, 2, 4) : heads[cur];
            emit(416, {l.raw}, tmp(i, 2));
            emit(417, tmp(i, 2), tmp(i, 2, 2));
            emit(418, tmp(i, 4), head);
            emit(419, head, tmp(i + 1, 4));
            emit(420, join(head, tmp(i + 1, 4)), tmp(i + 1, 4, 4));
            emit(421, tmp(i + 1, 4, 4), l.features[cur]);
        }
        prepareEnd = steps.size();
        sectionEnds.push_back(prepareEnd);
        if (mask) {
            emit(427, join(heads[prev], heads[cur]), tmp(0, 2));
            emit(428, join(tmp(0, 2), {maskData[1]}), tmp(1, 2, 2));
            emit(429, tmp(1, 2, 2), tmp(1, 2));
            emit(430, tmp(1, 2), tmp(1, 2, 2));
            emit(431, tmp(1, 2, 2), maskData);
            sectionEnds.push_back(steps.size());
        }
        for (int i = levels - 1; i >= 0; i--) {
            auto &l = pyramid[i], &coarse = pyramid[i + 1];
            if (i == levels - 1) flowStarts[0] = steps.size();
            if (i <= 2) flowStarts[3 - i] = steps.size();
            const int a = i + 1, b = i + 2;
            auto pair = [&](int dir) { return join(l.features[prev ^ dir], l.features[cur ^ dir]); };
            auto scratch = [&](int d, int index, int count, int start = 0) {
                return tmp(index, count, start + (pairedFlow && d ? (index == a ? 4 : 8) : 0));
            };
            for (int d = 0; d < 2; d++) {
                const Ids prior = i + 1 < levels ? Ids{coarse.mv[d]} : Ids{};
                emit(405, join(pair(d), prior), scratch(d, a, 3));
                emit(406, scratch(d, a, 3), scratch(d, b, 4));
                emit(407, scratch(d, b, 4), scratch(d, b, 4, 4));
                emit(408, scratch(d, b, 4, 4), scratch(d, b, 4));
                emit(409, scratch(d, b, 4), scratch(d, b, 4, 4));
                emit(432, scratch(d, b, 4, 4), scratch(d, a, 4));
                emit(410, join(scratch(d, a, 4), prior), {l.mv[d]});
            }
            if (i < 3)
                for (int d = 0; d < 2; d++) {
                    const Ids prior = i < 2 ? Ids{coarse.fine[d]} : Ids{};
                    emit(411, join(pair(d), prior), scratch(d, a, 4));
                    emit(412, scratch(d, a, 4), scratch(d, b, 4));
                    emit(413, scratch(d, b, 4), scratch(d, b, 4, 4));
                    emit(414, scratch(d, b, 4, 4), scratch(d, b, 4));
                    emit(432, scratch(d, b, 4), scratch(d, a, 4));
                    emit(415, join(scratch(d, a, 4), prior), {l.fine[d]});
                }
            for (int d = 0; d < 2; d++) {
                auto in = pair(d);
                in.push_back(l.mv[d]);
                if (i < 3)
                    in.push_back(l.fine[d]);
                emit(422, in, scratch(d, a, 2));
                emit(423, scratch(d, a, 2), scratch(d, b, 2));
                emit(424, scratch(d, b, 2), scratch(d, b, 2, 2));
                emit(425, scratch(d, b, 2, 2), scratch(d, b, 2));
                emit(432, scratch(d, b, 2), scratch(d, a, 2));
                auto u = scratch(d, a, 2);
                if (i + 1 < levels) {
                    u.push_back(coarse.a[d]);
                    u.push_back(coarse.b[d]);
                }
                emit(426, u, {l.a[d], l.b[d]});
            }
            sectionEnds.push_back(steps.size());
        }
        auto& l = pyramid.front();

        emit(403, join(l.fine, l.b), mixed);
        synthBegin = steps.size();
        sectionEnds.push_back(synthBegin);
        Ids inputs = {originals[prev], originals[cur]};
        for (auto v : {l.mv, l.fine, l.a, l.b, mixed})
            inputs = join(inputs, v);
        if (mask)
            inputs.push_back(maskData.front());
        emit(404, inputs, {output});
    }
};
} // namespace fg4
