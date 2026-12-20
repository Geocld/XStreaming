#include "../../main/cpp/lsfg4/src/graph.hpp"
#include <cassert>
#include <cstdio>

int main() {
    for (auto h : {720, 1080, 1440}) {
        for (auto scale : {.75f, .85f, 1.f}) {
            fg4::Plan p({h * 16 / 9, h}, scale, true);
            for (int bank : {0, 1, 0}) {
                p.build(bank);
                assert(p.prepareEnd > 0 && p.prepareEnd < p.synthBegin);
                assert(p.synthBegin + 1 == p.steps.size());
                assert(p.steps.front().in.front() == fg4::Plan::source);
                assert(p.steps.back().out.front() == fg4::Plan::output);
                assert(p.steps.back().in[0] == p.originals[bank ^ 1]);
                assert(p.steps.back().in[1] == p.originals[bank]);
                assert(p.steps.back().in.size() == 13);
                for (const auto& pass : p.steps) {
                    assert(pass.groups.w > 0 && pass.groups.h > 0);
                    assert(pass.id >= 401 && pass.id <= 432);
                    for (int id : pass.in)
                        assert(id == fg4::Plan::source || size_t(id) < p.images.size());
                    for (int id : pass.out)
                        assert(id == fg4::Plan::output || size_t(id) < p.images.size());
                }
                if (scale == 1 && h != 1080) assert(p.steps.size() == (h == 720 ? 301 : 333));
            }
        }
    }
    std::puts("Validated two history banks, 9 configurations.");
}
