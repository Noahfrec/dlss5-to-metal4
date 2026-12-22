#pragma once

#include <stdbool.h>
#include <stdint.h>

#if defined(_WIN32)
    #define SL_EXPORT __declspec(dllexport)
#else
    #define SL_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum sl_result_t {
    SL_RESULT_OK                      = 0,
    SL_RESULT_ERROR_INVALID_PARAMETER = 1,
    SL_RESULT_ERROR_FEATURE_MISSING   = 2,
    SL_RESULT_ERROR_NOT_INITIALIZED   = 3,
    SL_RESULT_ERROR_RUNTIME           = 4
} sl_result_t;

typedef uint32_t sl_feature_t;

enum {
    SL_FEATURE_DLSS    = 0u,
    SL_FEATURE_DLSS_G  = 1000u,
    SL_FEATURE_DLSS_RR = 1001u
    /* DLSS 5 3D-Guided Neural Rendering is intentionally omitted */
};

typedef enum sl_buffer_type_t {
    SL_BUFFER_DEPTH                = 0,
    SL_BUFFER_MVEC                 = 1,
    SL_BUFFER_HUDLESS_COLOR        = 2,
    SL_BUFFER_SCALING_INPUT_COLOR  = 3,
    SL_BUFFER_SCALING_OUTPUT_COLOR = 4,
    SL_BUFFER_UI_COLOR_AND_ALPHA   = 5,
    SL_BUFFER_EXPOSURE             = 6,
    SL_BUFFER_DIFFUSE_ALBEDO       = 7,
    SL_BUFFER_SPECULAR_ALBEDO      = 8,
    SL_BUFFER_NORMALS              = 9,
    SL_BUFFER_ROUGHNESS            = 10,
    SL_BUFFER_REACTIVE_MASK        = 11
} sl_buffer_type_t;

typedef enum sl_dlss_mode_t {
    SL_DLSS_MODE_OFF               = 0,
    SL_DLSS_MODE_MAX_PERFORMANCE   = 1, /* 2.0x */
    SL_DLSS_MODE_BALANCED          = 2, /* 1.7x */
    SL_DLSS_MODE_MAX_QUALITY       = 3, /* 1.5x */
    SL_DLSS_MODE_ULTRA_PERFORMANCE = 4, /* 3.0x */
    SL_DLSS_MODE_DLAA              = 5  /* 1.0x */
} sl_dlss_mode_t;

typedef enum sl_dlssg_mode_t {
    SL_DLSSG_MODE_OFF  = 0,
    SL_DLSSG_MODE_ON   = 1,
    SL_DLSSG_MODE_AUTO = 2
} sl_dlssg_mode_t;

typedef struct sl_float2_t {
    float x;
    float y;
} sl_float2_t;

typedef struct sl_extent_t {
    uint32_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
} sl_extent_t;

typedef struct sl_preferences_t {
    uint32_t flags;
    const sl_feature_t* featuresToLoad;
    uint32_t numFeaturesToLoad;
    uint32_t applicationId;
} sl_preferences_t;

typedef struct sl_frame_token_t {
    uint32_t frameIndex;
} sl_frame_token_t;

typedef struct sl_constants_t {
    float cameraViewToClip[16];
    float worldToView[16];
    sl_float2_t jitterOffset;         /* Pixel space [-0.5, 0.5] */
    sl_float2_t mvecScale;            /* Scales raw MV to UV space: {1/W, 1/H} for pixel MV, {1, 1} for UV MV */
    bool depthInverted;
    bool reset;
    bool mvecJittered;
} sl_constants_t;

typedef struct sl_resource_t {
    void* native;
    uint32_t width;
    uint32_t height;
    uint32_t format;
} sl_resource_t;

typedef struct sl_resource_tag_t {
    const sl_resource_t* resource;
    sl_buffer_type_t type;
    sl_extent_t extent;
} sl_resource_tag_t;

typedef struct sl_dlss_options_t {
    sl_dlss_mode_t mode;
    uint32_t outputWidth;
    uint32_t outputHeight;
    bool colorBuffersHDR;
    bool useAutoExposure;
    float preExposure;
} sl_dlss_options_t;

typedef struct sl_dlssd_options_t {
    sl_dlss_mode_t mode;
    uint32_t outputWidth;
    uint32_t outputHeight;
    bool colorBuffersHDR;
    bool useAutoExposure;
} sl_dlssd_options_t;

typedef struct sl_dlssg_options_t {
    sl_dlssg_mode_t mode;
    uint32_t numFramesToGenerate;     /* DLSS 4/5 MFG allows 1..3; MetalFX clamps to 1 */
    uint32_t inputWidth;
    uint32_t inputHeight;
    uint32_t outputWidth;
    uint32_t outputHeight;
    bool colorBuffersHDR;
} sl_dlssg_options_t;

typedef struct sl_dlssg_state_t {
    uint32_t numFramesActuallyPresented; /* 1 when off, 2 when active (clamped 2x) */
    uint32_t maxNumFramesToGenerate;     /* Advertised max (1 for MetalFX) */
} sl_dlssg_state_t;

typedef struct sl_dlss_optimal_settings_t {
    uint32_t optimalRenderWidth;
    uint32_t optimalRenderHeight;
    uint32_t renderWidthMin;
    uint32_t renderHeightMin;
    uint32_t renderWidthMax;
    uint32_t renderHeightMax;
} sl_dlss_optimal_settings_t;

/* =========================================================================
 * Exported Streamline Interposer Entry Points (sl.interposer.dll)
 * ========================================================================= */

SL_EXPORT sl_result_t slInit(const sl_preferences_t* pref, uint64_t sdkVersion);
SL_EXPORT sl_result_t slShutdown(void);
SL_EXPORT sl_result_t slIsFeatureSupported(sl_feature_t feature, const void* adapterInfo);
SL_EXPORT sl_result_t slSetD3DDevice(void* d3dDevice);
SL_EXPORT sl_result_t slGetNewFrameToken(const sl_frame_token_t** token, const uint32_t* frameIndex);
SL_EXPORT sl_result_t slSetConstants(const sl_constants_t* values, const sl_frame_token_t* frame, uint32_t viewportId);
SL_EXPORT sl_result_t slSetTag(uint32_t viewportId, const sl_resource_tag_t* tags, uint32_t numTags, void* cmdBuffer);

SL_EXPORT sl_result_t slDLSSGetOptimalSettings(const sl_dlss_options_t* options, sl_dlss_optimal_settings_t* settings);
SL_EXPORT sl_result_t slDLSSSetOptions(uint32_t viewportId, const sl_dlss_options_t* options);
SL_EXPORT sl_result_t slDLSSDSetOptions(uint32_t viewportId, const sl_dlssd_options_t* options);
SL_EXPORT sl_result_t slDLSSGSetOptions(uint32_t viewportId, const sl_dlssg_options_t* options);
SL_EXPORT sl_result_t slDLSSGGetState(uint32_t viewportId, sl_dlssg_state_t* state);

SL_EXPORT sl_result_t slEvaluateFeature(
    sl_feature_t feature,
    const sl_frame_token_t* frame,
    const void* const* inputs,
    uint32_t numInputs,
    void* cmdBuffer
);

SL_EXPORT sl_result_t slFreeResources(sl_feature_t feature, uint32_t viewportId);

#ifdef __cplusplus
}
#endif
