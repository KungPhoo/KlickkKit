#include "win32/wgl_pixel_format.h"
#include <cassert>
#include <iostream>
#include <map>

using namespace KK::detail;

int main() {
    // The WGL query describes the multisample buffer even if the old GDI
    // descriptor had zero depth/stencil bits for single-sample buffers.
    std::map<int, GLPixelFormat> formats {
        {1, {1, 24, 8, 4, true}},
        {2, {2, 24, 0, 4, true}}, // missing stencil
        {3, {3, 16, 8, 4, true}}, // insufficient depth
        {4, {4, 24, 8, 2, true}},
        {5, {5, 24, 8, 0, true}},
        {6, {6, 24, 8, 4, false}}, // not an RGBA window format
        {7, {7, 24, 8, 8, true}}
    };
    std::vector<int> requests, applied;
    std::map<int, std::vector<int>> results {
        {4, {2, 3, 6, 7, 1}},
        {2, {4}},
        {1, {}},
        {0, {1, 2, 5}}
    };
    std::set<int> fail;
    auto candidates = [&](int count) {
        requests.push_back(count);
        return results[count];
    };
    auto inspect = [&](int index) -> std::optional<GLPixelFormat> {
        auto it = formats.find(index);
        return it == formats.end() ? std::nullopt : std::optional{it->second};
    };
    auto apply = [&](int index) {
        applied.push_back(index);
        return !fail.count(index);
    };
    auto run = [&](int count) {
        requests.clear();
        applied.clear();
        return selectWGLFormat(count, 24, 8, candidates, inspect, apply);
    };

    auto selected = run(4);
    assert(selected && selected->index == 1 && selected->samples == 4);
    assert(requests == std::vector<int>{4} && applied == std::vector<int>{1});

    // If the driver rejects the chosen format, try another matching candidate.
    fail.insert(1);
    selected = run(4);
    assert(selected && selected->index == 7 && selected->samples == 8);
    assert((applied == std::vector<int>{1, 7}));

    // Reject invalid depth/stencil formats and reduce MSAA without reducing
    // the requested depth/stencil precision.
    fail.insert(7);
    selected = run(4);
    assert(selected && selected->index == 4 && selected->samples == 2);
    assert((requests == std::vector<int>{4, 2}));

    fail.insert(4);
    selected = run(4);
    assert(selected && selected->index == 5 && selected->samples == 0);
    assert((requests == std::vector<int>{4, 2, 1, 0}));

    // Disabling MSAA must not accidentally select a multisampled candidate.
    fail.clear();
    selected = run(0);
    assert(selected && selected->index == 5 && selected->samples == 0);
    assert(requests == std::vector<int>{0} && applied == std::vector<int>{5});

    fail = {1, 4, 5, 7};
    assert(!run(4));

    std::cout << "WGL pixel format selection tests passed\n";
}
