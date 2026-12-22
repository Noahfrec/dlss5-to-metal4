#include "unified_upscaler.h"

#include <algorithm>
#include <cmath>

namespace {
const UnifiedBackendOps* g_backend = nullptr;
}

extern "C" {

void unified_register_backend(const UnifiedBackendOps* ops) {
    g_backend = ops;
}

const UnifiedBackendOps* unified_get_backend(void) {
    return g_backend;
}

void unified_streamline_mv_to_pixels(
    uint32_t refWidth,
    uint32_t refHeight,
    float slMvecScaleX,
    float slMvecScaleY,
    bool flipY,
    float* outScaleX,
    float* outScaleY
) {
    /* Streamline expects mvecScale to convert raw MVs into UV space:
     *   - Pixel-space MVs pass {1/W, 1/H} -> multiplying by {W, H} yields {1, 1} for MetalFX.
     *   - UV-space MVs pass {1, 1}        -> multiplying by {W, H} yields {W, H} for MetalFX.
     */
    const float sxRaw = (slMvecScaleX == 0.0f) ? 1.0f : slMvecScaleX;
    const float syRaw = (slMvecScaleY == 0.0f) ? 1.0f : slMvecScaleY;

    float sx = sxRaw * static_cast<float>(refWidth);
    float sy = syRaw * static_cast<float>(refHeight);

    if (flipY) {
        sy = -sy;
    }

    if (outScaleX) *outScaleX = sx;
    if (outScaleY) *outScaleY = sy;
}

void unified_clamp_subrect(
    uint32_t requestedWidth,
    uint32_t requestedHeight,
    uint32_t maxWidth,
    uint32_t maxHeight,
    uint32_t* outWidth,
    uint32_t* outHeight
) {
    const uint32_t safeMaxW = std::max<uint32_t>(1u, maxWidth);
    const uint32_t safeMaxH = std::max<uint32_t>(1u, maxHeight);

    const uint32_t w = (requestedWidth == 0) ? safeMaxW : std::min(requestedWidth, safeMaxW);
    const uint32_t h = (requestedHeight == 0) ? safeMaxH : std::min(requestedHeight, safeMaxH);

    if (outWidth) *outWidth = w;
    if (outHeight) *outHeight = h;
}

uint32_t unified_clamp_fg_interpolated_frames(uint32_t requestedFrames) {
    if (requestedFrames == 0) {
        return 0;
    }
    return 1;
}

void unified_calc_render_resolution(
    uint32_t outputWidth,
    uint32_t outputHeight,
    float scaleFactor,
    uint32_t* outInputWidth,
    uint32_t* outInputHeight
) {
    const float safeScale = std::max(1.0f, scaleFactor);
    uint32_t w = static_cast<uint32_t>(std::lround(static_cast<float>(outputWidth) / safeScale));
    uint32_t h = static_cast<uint32_t>(std::lround(static_cast<float>(outputHeight) / safeScale));

    w = std::max<uint32_t>(2u, w & ~1u);
    h = std::max<uint32_t>(2u, h & ~1u);

    if (outInputWidth) *outInputWidth = w;
    if (outInputHeight) *outInputHeight = h;
}

} /* extern "C" */
