#pragma once

#include "../rect.h"

namespace KK::detail {

// Center an outer window rectangle in a monitor's usable work area.
// If the window is too large for either axis, keep that edge accessible
// rather than cutting off the top/left of the window or shrinking its content.
inline Vec centeredModalPosition(const Rect& workArea, Vec frameSize) {
    return workArea.origin + Vec {
        std::max(0, (workArea.width() - frameSize.x) / 2),
        std::max(0, (workArea.height() - frameSize.y) / 2)
    };
}

} // namespace KK::detail
