#pragma once

// Platform-independent selection policy for the Win32 WGL backend. The
// caller obtains the actual format attributes from WGL (not from GDI).
#include <algorithm>
#include <optional>
#include <set>
#include <vector>

namespace KK::detail {

struct GLPixelFormat {
    int index = 0;
    int depthBits = 0;
    int stencilBits = 0;
    int samples = 0;
    bool usableWindowRGBA = false;
};

inline bool meetsRequirements(const GLPixelFormat& format, int depth, int stencil) {
    return format.index > 0 && format.usableWindowRGBA &&
        format.depthBits >= depth && format.stencilBits >= stencil;
}

// "candidates" returns the driver's ordered list for a requested sample
// count. "inspect" validates each returned index; "apply" attempts to set
// the window format. Stop immediately after the first successful apply,
// because Windows does not allow changing a window's pixel format twice.
template<class Candidates, class Inspect, class Apply>
std::optional<GLPixelFormat> selectWGLFormat(int requestedSamples, int depth, int stencil,
                                           Candidates candidates, Inspect inspect, Apply apply) {
    std::set<int> rejected;
    for (int count = std::max(0, requestedSamples); ; count /= 2) {
        std::vector<GLPixelFormat> valid;
        for (int index : candidates(count)) {
            if (rejected.count(index)) continue;
            auto format = inspect(index);
            if (!format || !meetsRequirements(*format, depth, stencil)) continue;
            if (count > 0 ? format->samples < count : format->samples != 0) continue;
            valid.push_back(*format);
        }
        // Prefer the closest sample count and preserve driver order for ties.
        std::stable_sort(valid.begin(), valid.end(),
            [](const GLPixelFormat& a, const GLPixelFormat& b) { return a.samples < b.samples; });
        for (const auto& format : valid) {
            if (apply(format.index)) return format;
            rejected.insert(format.index);
        }
        if (count == 0) break;
    }
    return std::nullopt;
}

} // namespace KK::detail
