#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum UnifiedPixelFormat {
    UNIFIED_FORMAT_RGBA16_FLOAT = 0,
    UNIFIED_FORMAT_RGBA8_UNORM  = 1,
    UNIFIED_FORMAT_RG16_FLOAT   = 2,
    UNIFIED_FORMAT_R32_FLOAT    = 3,
    UNIFIED_FORMAT_R16_FLOAT    = 4,
    UNIFIED_FORMAT_R8_UNORM     = 5
} UnifiedPixelFormat;

typedef struct UnifiedUpscaleInitDesc {
    void* deviceHandle;               /* id<MTLDevice> on macOS, ID3D12Device* on Windows */
    uint32_t maxInputWidth;
    uint32_t maxInputHeight;
    uint32_t outputWidth;
    uint32_t outputHeight;
    UnifiedPixelFormat colorFormat;
    UnifiedPixelFormat depthFormat;
    UnifiedPixelFormat motionFormat;
    UnifiedPixelFormat outputFormat;
    UnifiedPixelFormat reactiveFormat;
    bool depthReversed;
    bool autoExposure;
    bool reactiveMaskEnabled;
    bool dynamicResolution;
    float minScaleFactor;
    float maxScaleFactor;
} UnifiedUpscaleInitDesc;

typedef struct UnifiedUpscaleDispatchDesc {
    void* commandBufferHandle;        /* id<MTL4CommandBuffer> on macOS */
    void* colorTexture;
    void* depthTexture;
    void* motionTexture;
    void* exposureTexture;
    void* reactiveMaskTexture;
    void* outputTexture;
    uint32_t inputContentWidth;
    uint32_t inputContentHeight;
    float jitterOffsetX;
    float jitterOffsetY;
    float motionVectorScaleX;
    float motionVectorScaleY;
    float preExposure;
    bool depthReversed;
    bool resetHistory;
} UnifiedUpscaleDispatchDesc;

typedef struct UnifiedDenoisedUpscaleInitDesc {
    void* deviceHandle;
    uint32_t maxInputWidth;
    uint32_t maxInputHeight;
    uint32_t outputWidth;
    uint32_t outputHeight;
    UnifiedPixelFormat colorFormat;
    UnifiedPixelFormat depthFormat;
    UnifiedPixelFormat motionFormat;
    UnifiedPixelFormat diffuseAlbedoFormat;
    UnifiedPixelFormat specularAlbedoFormat;
    UnifiedPixelFormat normalFormat;
    UnifiedPixelFormat roughnessFormat;
    UnifiedPixelFormat outputFormat;
    bool depthReversed;
    bool autoExposure;
    bool dynamicResolution;
    float minScaleFactor;
    float maxScaleFactor;
} UnifiedDenoisedUpscaleInitDesc;

typedef struct UnifiedDenoisedUpscaleDispatchDesc {
    void* commandBufferHandle;
    void* colorTexture;
    void* depthTexture;
    void* motionTexture;
    void* diffuseAlbedoTexture;
    void* specularAlbedoTexture;
    void* normalTexture;
    void* roughnessTexture;
    void* exposureTexture;
    void* outputTexture;
    uint32_t inputContentWidth;
    uint32_t inputContentHeight;
    float jitterOffsetX;
    float jitterOffsetY;
    float motionVectorScaleX;
    float motionVectorScaleY;
    float worldToViewMatrix[16];      /* Column-major 4x4 matrix */
    float viewToClipMatrix[16];       /* Column-major 4x4 matrix */
    bool depthReversed;
    bool resetHistory;
} UnifiedDenoisedUpscaleDispatchDesc;

typedef struct UnifiedFrameGenInitDesc {
    void* deviceHandle;
    void* linkedUpscalerContext;      /* Optional MTL4FXTemporalScaler handle */
    uint32_t inputWidth;
    uint32_t inputHeight;
    uint32_t outputWidth;
    uint32_t outputHeight;
    UnifiedPixelFormat colorFormat;
    UnifiedPixelFormat depthFormat;
    UnifiedPixelFormat motionFormat;
    UnifiedPixelFormat outputFormat;
    UnifiedPixelFormat uiFormat;
    uint32_t requestedInterpolatedFrames;
    uint32_t effectiveInterpolatedFrames; /* Clamped to 1 (2x) for MTL4FXFrameInterpolator */
} UnifiedFrameGenInitDesc;

typedef struct UnifiedFrameGenDispatchDesc {
    void* commandBufferHandle;        /* id<MTL4CommandBuffer> on macOS */
    void* colorTexture;
    void* prevColorTexture;
    void* depthTexture;
    void* motionTexture;
    void* uiTexture;
    void* outputTexture;
    float jitterOffsetX;
    float jitterOffsetY;
    float motionVectorScaleX;
    float motionVectorScaleY;
    bool depthReversed;
    bool shouldResetHistory;
} UnifiedFrameGenDispatchDesc;

typedef struct UnifiedBackendOps {
    void* (*createUpscaler)(const UnifiedUpscaleInitDesc* desc);
    bool  (*dispatchUpscaler)(void* backendCtx, const UnifiedUpscaleDispatchDesc* desc);
    void  (*destroyUpscaler)(void* backendCtx);

    void* (*createDenoisedUpscaler)(const UnifiedDenoisedUpscaleInitDesc* desc);
    bool  (*dispatchDenoisedUpscaler)(void* backendCtx, const UnifiedDenoisedUpscaleDispatchDesc* desc);
    void  (*destroyDenoisedUpscaler)(void* backendCtx);

    void* (*createFrameGen)(const UnifiedFrameGenInitDesc* desc);
    bool  (*dispatchFrameGen)(void* backendCtx, const UnifiedFrameGenDispatchDesc* desc);
    void  (*destroyFrameGen)(void* backendCtx);
} UnifiedBackendOps;

void unified_register_backend(const UnifiedBackendOps* ops);
const UnifiedBackendOps* unified_get_backend(void);

void unified_streamline_mv_to_pixels(
    uint32_t refWidth,
    uint32_t refHeight,
    float slMvecScaleX,
    float slMvecScaleY,
    bool flipY,
    float* outScaleX,
    float* outScaleY
);

void unified_clamp_subrect(
    uint32_t requestedWidth,
    uint32_t requestedHeight,
    uint32_t maxWidth,
    uint32_t maxHeight,
    uint32_t* outWidth,
    uint32_t* outHeight
);

uint32_t unified_clamp_fg_interpolated_frames(uint32_t requestedFrames);

void unified_calc_render_resolution(
    uint32_t outputWidth,
    uint32_t outputHeight,
    float scaleFactor,
    uint32_t* outInputWidth,
    uint32_t* outInputHeight
);

#ifdef __cplusplus
}
#endif
