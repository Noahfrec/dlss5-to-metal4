#include "sl_abi.h"
#include "unified_upscaler.h"

#include <cstring>

namespace {

struct TaggedBuffers {
    void* depth = nullptr;
    void* mvec = nullptr;
    void* hudlessColor = nullptr;
    void* inputColor = nullptr;
    void* outputColor = nullptr;
    void* uiColor = nullptr;
    void* exposure = nullptr;
    void* diffuseAlbedo = nullptr;
    void* specularAlbedo = nullptr;
    void* normals = nullptr;
    void* roughness = nullptr;
    void* reactiveMask = nullptr;

    uint32_t inputContentWidth = 0;
    uint32_t inputContentHeight = 0;
};

struct StreamlineState {
    bool initialized = false;
    void* device = nullptr;
    uint32_t nextFrameIndex = 1;
    sl_frame_token_t activeToken{0};

    sl_constants_t constants{};
    TaggedBuffers tags{};

    /* DLSS Super Resolution */
    bool dlssConfigured = false;
    sl_dlss_options_t dlssOpts{};
    uint32_t dlssMaxInW = 0;
    uint32_t dlssMaxInH = 0;
    void* upscalerCtx = nullptr;

    /* DLSS Ray Reconstruction */
    bool dlssdConfigured = false;
    sl_dlssd_options_t dlssdOpts{};
    uint32_t dlssdMaxInW = 0;
    uint32_t dlssdMaxInH = 0;
    void* denoisedCtx = nullptr;

    /* DLSS Frame Generation */
    bool dlssgConfigured = false;
    sl_dlssg_options_t dlssgOpts{};
    uint32_t effectiveGeneratedFrames = 0;
    void* frameGenCtx = nullptr;
    void* prevColorTex = nullptr;
    bool hasPrevFgFrame = false;
    uint32_t lastFgFrameIndex = 0;
};

StreamlineState g_sl;

float mode_to_scale(sl_dlss_mode_t mode) {
    switch (mode) {
        case SL_DLSS_MODE_DLAA:              return 1.0f;
        case SL_DLSS_MODE_MAX_QUALITY:       return 1.5f;
        case SL_DLSS_MODE_BALANCED:          return 1.7f;
        case SL_DLSS_MODE_MAX_PERFORMANCE:   return 2.0f;
        case SL_DLSS_MODE_ULTRA_PERFORMANCE: return 3.0f;
        case SL_DLSS_MODE_OFF:
        default:                             return 1.0f;
    }
}

void destroy_feature_ctx(sl_feature_t feature) {
    const UnifiedBackendOps* backend = unified_get_backend();
    if (feature == SL_FEATURE_DLSS && g_sl.upscalerCtx) {
        if (backend && backend->destroyUpscaler) {
            backend->destroyUpscaler(g_sl.upscalerCtx);
        }
        g_sl.upscalerCtx = nullptr;
    } else if (feature == SL_FEATURE_DLSS_RR && g_sl.denoisedCtx) {
        if (backend && backend->destroyDenoisedUpscaler) {
            backend->destroyDenoisedUpscaler(g_sl.denoisedCtx);
        }
        g_sl.denoisedCtx = nullptr;
    } else if (feature == SL_FEATURE_DLSS_G && g_sl.frameGenCtx) {
        if (backend && backend->destroyFrameGen) {
            backend->destroyFrameGen(g_sl.frameGenCtx);
        }
        g_sl.frameGenCtx = nullptr;
        g_sl.prevColorTex = nullptr;
        g_sl.hasPrevFgFrame = false;
    }
}

} /* namespace */

extern "C" {

SL_EXPORT sl_result_t slInit(const sl_preferences_t* pref, uint64_t sdkVersion) {
    (void)sdkVersion;
    if (!pref) return SL_RESULT_ERROR_INVALID_PARAMETER;
    g_sl = StreamlineState{};
    g_sl.initialized = true;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slShutdown(void) {
    if (!g_sl.initialized) return SL_RESULT_OK;
    destroy_feature_ctx(SL_FEATURE_DLSS);
    destroy_feature_ctx(SL_FEATURE_DLSS_RR);
    destroy_feature_ctx(SL_FEATURE_DLSS_G);
    g_sl = StreamlineState{};
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slIsFeatureSupported(sl_feature_t feature, const void* adapterInfo) {
    (void)adapterInfo;
    if (feature == SL_FEATURE_DLSS ||
        feature == SL_FEATURE_DLSS_RR ||
        feature == SL_FEATURE_DLSS_G) {
        return SL_RESULT_OK;
    }
    return SL_RESULT_ERROR_FEATURE_MISSING;
}

SL_EXPORT sl_result_t slSetD3DDevice(void* d3dDevice) {
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!d3dDevice) return SL_RESULT_ERROR_INVALID_PARAMETER;
    g_sl.device = d3dDevice;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slGetNewFrameToken(const sl_frame_token_t** token, const uint32_t* frameIndex) {
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!token) return SL_RESULT_ERROR_INVALID_PARAMETER;

    if (frameIndex) {
        g_sl.activeToken.frameIndex = *frameIndex;
    } else {
        g_sl.activeToken.frameIndex = g_sl.nextFrameIndex++;
    }

    *token = &g_sl.activeToken;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slSetConstants(
    const sl_constants_t* values,
    const sl_frame_token_t* frame,
    uint32_t viewportId
) {
    (void)frame;
    (void)viewportId;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!values) return SL_RESULT_ERROR_INVALID_PARAMETER;
    g_sl.constants = *values;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slSetTag(
    uint32_t viewportId,
    const sl_resource_tag_t* tags,
    uint32_t numTags,
    void* cmdBuffer
) {
    (void)viewportId;
    (void)cmdBuffer;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!tags && numTags > 0) return SL_RESULT_ERROR_INVALID_PARAMETER;

    for (uint32_t i = 0; i < numTags; ++i) {
        void* native = tags[i].resource ? tags[i].resource->native : nullptr;
        switch (tags[i].type) {
            case SL_BUFFER_DEPTH:
                g_sl.tags.depth = native;
                break;
            case SL_BUFFER_MVEC:
                g_sl.tags.mvec = native;
                break;
            case SL_BUFFER_HUDLESS_COLOR:
                g_sl.tags.hudlessColor = native;
                break;
            case SL_BUFFER_SCALING_INPUT_COLOR:
                g_sl.tags.inputColor = native;
                if (tags[i].extent.width > 0 && tags[i].extent.height > 0) {
                    g_sl.tags.inputContentWidth  = tags[i].extent.width;
                    g_sl.tags.inputContentHeight = tags[i].extent.height;
                } else if (tags[i].resource) {
                    g_sl.tags.inputContentWidth  = tags[i].resource->width;
                    g_sl.tags.inputContentHeight = tags[i].resource->height;
                }
                break;
            case SL_BUFFER_SCALING_OUTPUT_COLOR:
                g_sl.tags.outputColor = native;
                break;
            case SL_BUFFER_UI_COLOR_AND_ALPHA:
                g_sl.tags.uiColor = native;
                break;
            case SL_BUFFER_EXPOSURE:
                g_sl.tags.exposure = native;
                break;
            case SL_BUFFER_DIFFUSE_ALBEDO:
                g_sl.tags.diffuseAlbedo = native;
                break;
            case SL_BUFFER_SPECULAR_ALBEDO:
                g_sl.tags.specularAlbedo = native;
                break;
            case SL_BUFFER_NORMALS:
                g_sl.tags.normals = native;
                break;
            case SL_BUFFER_ROUGHNESS:
                g_sl.tags.roughness = native;
                break;
            case SL_BUFFER_REACTIVE_MASK:
                g_sl.tags.reactiveMask = native;
                break;
            default:
                break;
        }
    }
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slDLSSGetOptimalSettings(
    const sl_dlss_options_t* options,
    sl_dlss_optimal_settings_t* settings
) {
    if (!options || !settings || options->outputWidth == 0 || options->outputHeight == 0) {
        return SL_RESULT_ERROR_INVALID_PARAMETER;
    }

    const float scale = mode_to_scale(options->mode);
    unified_calc_render_resolution(
        options->outputWidth,
        options->outputHeight,
        scale,
        &settings->optimalRenderWidth,
        &settings->optimalRenderHeight
    );

    unified_calc_render_resolution(
        options->outputWidth,
        options->outputHeight,
        3.0f,
        &settings->renderWidthMin,
        &settings->renderHeightMin
    );
    settings->renderWidthMax  = options->outputWidth;
    settings->renderHeightMax = options->outputHeight;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slDLSSSetOptions(uint32_t viewportId, const sl_dlss_options_t* options) {
    (void)viewportId;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!options) return SL_RESULT_ERROR_INVALID_PARAMETER;

    g_sl.dlssOpts = *options;
    if (options->mode == SL_DLSS_MODE_OFF) {
        destroy_feature_ctx(SL_FEATURE_DLSS);
        g_sl.dlssConfigured = false;
        return SL_RESULT_OK;
    }

    if (options->outputWidth == 0 || options->outputHeight == 0) {
        return SL_RESULT_ERROR_INVALID_PARAMETER;
    }

    unified_calc_render_resolution(
        options->outputWidth,
        options->outputHeight,
        mode_to_scale(options->mode),
        &g_sl.dlssMaxInW,
        &g_sl.dlssMaxInH
    );

    destroy_feature_ctx(SL_FEATURE_DLSS);

    const UnifiedBackendOps* backend = unified_get_backend();
    if (backend && backend->createUpscaler) {
        UnifiedUpscaleInitDesc init{};
        init.deviceHandle        = g_sl.device;
        init.maxInputWidth       = g_sl.dlssMaxInW;
        init.maxInputHeight      = g_sl.dlssMaxInH;
        init.outputWidth         = options->outputWidth;
        init.outputHeight        = options->outputHeight;
        init.colorFormat         = options->colorBuffersHDR ? UNIFIED_FORMAT_RGBA16_FLOAT : UNIFIED_FORMAT_RGBA8_UNORM;
        init.depthFormat         = UNIFIED_FORMAT_R32_FLOAT;
        init.motionFormat        = UNIFIED_FORMAT_RG16_FLOAT;
        init.outputFormat        = init.colorFormat;
        init.reactiveFormat      = UNIFIED_FORMAT_R8_UNORM;
        init.depthReversed       = g_sl.constants.depthInverted;
        init.autoExposure        = options->useAutoExposure;
        init.reactiveMaskEnabled = true;
        init.dynamicResolution   = true;
        init.minScaleFactor      = 1.0f;
        init.maxScaleFactor      = 3.0f;

        g_sl.upscalerCtx = backend->createUpscaler(&init);
        if (!g_sl.upscalerCtx) return SL_RESULT_ERROR_RUNTIME;
    }

    g_sl.dlssConfigured = true;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slDLSSDSetOptions(uint32_t viewportId, const sl_dlssd_options_t* options) {
    (void)viewportId;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!options) return SL_RESULT_ERROR_INVALID_PARAMETER;

    g_sl.dlssdOpts = *options;
    if (options->mode == SL_DLSS_MODE_OFF) {
        destroy_feature_ctx(SL_FEATURE_DLSS_RR);
        g_sl.dlssdConfigured = false;
        return SL_RESULT_OK;
    }

    if (options->outputWidth == 0 || options->outputHeight == 0) {
        return SL_RESULT_ERROR_INVALID_PARAMETER;
    }

    unified_calc_render_resolution(
        options->outputWidth,
        options->outputHeight,
        mode_to_scale(options->mode),
        &g_sl.dlssdMaxInW,
        &g_sl.dlssdMaxInH
    );

    destroy_feature_ctx(SL_FEATURE_DLSS_RR);

    const UnifiedBackendOps* backend = unified_get_backend();
    if (backend && backend->createDenoisedUpscaler) {
        UnifiedDenoisedUpscaleInitDesc init{};
        init.deviceHandle         = g_sl.device;
        init.maxInputWidth        = g_sl.dlssdMaxInW;
        init.maxInputHeight       = g_sl.dlssdMaxInH;
        init.outputWidth          = options->outputWidth;
        init.outputHeight         = options->outputHeight;
        init.colorFormat          = options->colorBuffersHDR ? UNIFIED_FORMAT_RGBA16_FLOAT : UNIFIED_FORMAT_RGBA8_UNORM;
        init.depthFormat          = UNIFIED_FORMAT_R32_FLOAT;
        init.motionFormat         = UNIFIED_FORMAT_RG16_FLOAT;
        init.diffuseAlbedoFormat  = UNIFIED_FORMAT_RGBA16_FLOAT;
        init.specularAlbedoFormat = UNIFIED_FORMAT_RGBA16_FLOAT;
        init.normalFormat         = UNIFIED_FORMAT_RGBA16_FLOAT;
        init.roughnessFormat      = UNIFIED_FORMAT_R16_FLOAT;
        init.outputFormat         = init.colorFormat;
        init.depthReversed        = g_sl.constants.depthInverted;
        init.autoExposure         = options->useAutoExposure;
        init.dynamicResolution    = true;
        init.minScaleFactor       = 1.0f;
        init.maxScaleFactor       = 3.0f;

        g_sl.denoisedCtx = backend->createDenoisedUpscaler(&init);
        if (!g_sl.denoisedCtx) return SL_RESULT_ERROR_RUNTIME;
    }

    g_sl.dlssdConfigured = true;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slDLSSGSetOptions(uint32_t viewportId, const sl_dlssg_options_t* options) {
    (void)viewportId;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!options) return SL_RESULT_ERROR_INVALID_PARAMETER;

    g_sl.dlssgOpts = *options;
    if (options->mode == SL_DLSSG_MODE_OFF) {
        g_sl.effectiveGeneratedFrames = 0;
        destroy_feature_ctx(SL_FEATURE_DLSS_G);
        g_sl.dlssgConfigured = false;
        return SL_RESULT_OK;
    }

    if (options->outputWidth == 0 || options->outputHeight == 0) {
        return SL_RESULT_ERROR_INVALID_PARAMETER;
    }

    const uint32_t requested = (options->numFramesToGenerate == 0) ? 1u : options->numFramesToGenerate;
    g_sl.effectiveGeneratedFrames = unified_clamp_fg_interpolated_frames(requested);

    destroy_feature_ctx(SL_FEATURE_DLSS_G);

    const UnifiedBackendOps* backend = unified_get_backend();
    if (backend && backend->createFrameGen) {
        UnifiedFrameGenInitDesc init{};
        init.deviceHandle                = g_sl.device;
        init.linkedUpscalerContext       = g_sl.upscalerCtx;
        init.inputWidth                  = options->inputWidth ? options->inputWidth : options->outputWidth;
        init.inputHeight                 = options->inputHeight ? options->inputHeight : options->outputHeight;
        init.outputWidth                 = options->outputWidth;
        init.outputHeight                = options->outputHeight;
        init.colorFormat                 = options->colorBuffersHDR ? UNIFIED_FORMAT_RGBA16_FLOAT : UNIFIED_FORMAT_RGBA8_UNORM;
        init.depthFormat                 = UNIFIED_FORMAT_R32_FLOAT;
        init.motionFormat                = UNIFIED_FORMAT_RG16_FLOAT;
        init.outputFormat                = init.colorFormat;
        init.uiFormat                    = UNIFIED_FORMAT_RGBA8_UNORM;
        init.requestedInterpolatedFrames = requested;
        init.effectiveInterpolatedFrames = g_sl.effectiveGeneratedFrames;

        g_sl.frameGenCtx = backend->createFrameGen(&init);
        if (!g_sl.frameGenCtx) return SL_RESULT_ERROR_RUNTIME;
    }

    g_sl.dlssgConfigured = true;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slDLSSGGetState(uint32_t viewportId, sl_dlssg_state_t* state) {
    (void)viewportId;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    if (!state) return SL_RESULT_ERROR_INVALID_PARAMETER;

    state->maxNumFramesToGenerate     = 1u; /* MetalFX MTL4FXFrameInterpolator is 2x (1 generated frame) */
    state->numFramesActuallyPresented = g_sl.dlssgConfigured ? (1u + g_sl.effectiveGeneratedFrames) : 1u;
    return SL_RESULT_OK;
}

SL_EXPORT sl_result_t slEvaluateFeature(
    sl_feature_t feature,
    const sl_frame_token_t* frame,
    const void* const* inputs,
    uint32_t numInputs,
    void* cmdBuffer
) {
    (void)inputs;
    (void)numInputs;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;

    const UnifiedBackendOps* backend = unified_get_backend();

    if (feature == SL_FEATURE_DLSS) {
        if (!g_sl.dlssConfigured) return SL_RESULT_OK;
        if (!g_sl.tags.inputColor || !g_sl.tags.outputColor) return SL_RESULT_ERROR_INVALID_PARAMETER;

        UnifiedUpscaleDispatchDesc dispatch{};
        dispatch.commandBufferHandle = cmdBuffer;
        dispatch.colorTexture        = g_sl.tags.inputColor;
        dispatch.depthTexture        = g_sl.tags.depth;
        dispatch.motionTexture       = g_sl.tags.mvec;
        dispatch.exposureTexture     = g_sl.tags.exposure;
        dispatch.reactiveMaskTexture = g_sl.tags.reactiveMask;
        dispatch.outputTexture       = g_sl.tags.outputColor;
        dispatch.jitterOffsetX       = g_sl.constants.jitterOffset.x;
        dispatch.jitterOffsetY       = g_sl.constants.jitterOffset.y;
        dispatch.preExposure         = (g_sl.dlssOpts.preExposure > 0.0f) ? g_sl.dlssOpts.preExposure : 1.0f;
        dispatch.depthReversed       = g_sl.constants.depthInverted;
        dispatch.resetHistory        = g_sl.constants.reset;

        unified_clamp_subrect(
            g_sl.tags.inputContentWidth,
            g_sl.tags.inputContentHeight,
            g_sl.dlssMaxInW,
            g_sl.dlssMaxInH,
            &dispatch.inputContentWidth,
            &dispatch.inputContentHeight
        );

        unified_streamline_mv_to_pixels(
            dispatch.inputContentWidth,
            dispatch.inputContentHeight,
            g_sl.constants.mvecScale.x,
            g_sl.constants.mvecScale.y,
            false,
            &dispatch.motionVectorScaleX,
            &dispatch.motionVectorScaleY
        );

        if (backend && backend->dispatchUpscaler && g_sl.upscalerCtx) {
            if (!backend->dispatchUpscaler(g_sl.upscalerCtx, &dispatch)) {
                return SL_RESULT_ERROR_RUNTIME;
            }
        }
        return SL_RESULT_OK;
    }

    if (feature == SL_FEATURE_DLSS_RR) {
        if (!g_sl.dlssdConfigured) return SL_RESULT_OK;
        if (!g_sl.tags.inputColor || !g_sl.tags.outputColor) return SL_RESULT_ERROR_INVALID_PARAMETER;

        UnifiedDenoisedUpscaleDispatchDesc dispatch{};
        dispatch.commandBufferHandle   = cmdBuffer;
        dispatch.colorTexture          = g_sl.tags.inputColor;
        dispatch.depthTexture          = g_sl.tags.depth;
        dispatch.motionTexture         = g_sl.tags.mvec;
        dispatch.diffuseAlbedoTexture  = g_sl.tags.diffuseAlbedo;
        dispatch.specularAlbedoTexture = g_sl.tags.specularAlbedo;
        dispatch.normalTexture         = g_sl.tags.normals;
        dispatch.roughnessTexture      = g_sl.tags.roughness;
        dispatch.exposureTexture       = g_sl.tags.exposure;
        dispatch.outputTexture         = g_sl.tags.outputColor;
        dispatch.jitterOffsetX         = g_sl.constants.jitterOffset.x;
        dispatch.jitterOffsetY         = g_sl.constants.jitterOffset.y;
        dispatch.depthReversed         = g_sl.constants.depthInverted;
        dispatch.resetHistory          = g_sl.constants.reset;
        std::memcpy(dispatch.worldToViewMatrix, g_sl.constants.worldToView, sizeof(dispatch.worldToViewMatrix));
        std::memcpy(dispatch.viewToClipMatrix, g_sl.constants.cameraViewToClip, sizeof(dispatch.viewToClipMatrix));

        unified_clamp_subrect(
            g_sl.tags.inputContentWidth,
            g_sl.tags.inputContentHeight,
            g_sl.dlssdMaxInW,
            g_sl.dlssdMaxInH,
            &dispatch.inputContentWidth,
            &dispatch.inputContentHeight
        );

        unified_streamline_mv_to_pixels(
            dispatch.inputContentWidth,
            dispatch.inputContentHeight,
            g_sl.constants.mvecScale.x,
            g_sl.constants.mvecScale.y,
            false,
            &dispatch.motionVectorScaleX,
            &dispatch.motionVectorScaleY
        );

        if (backend && backend->dispatchDenoisedUpscaler && g_sl.denoisedCtx) {
            if (!backend->dispatchDenoisedUpscaler(g_sl.denoisedCtx, &dispatch)) {
                return SL_RESULT_ERROR_RUNTIME;
            }
        }
        return SL_RESULT_OK;
    }

    if (feature == SL_FEATURE_DLSS_G) {
        if (!g_sl.dlssgConfigured) return SL_RESULT_OK;
        void* currentColor = g_sl.tags.hudlessColor ? g_sl.tags.hudlessColor : g_sl.tags.inputColor;
        if (!currentColor || !g_sl.tags.outputColor) return SL_RESULT_ERROR_INVALID_PARAMETER;

        const uint32_t frameIdx = frame ? frame->frameIndex : g_sl.activeToken.frameIndex;
        const bool disjointFrame = g_sl.hasPrevFgFrame && (frameIdx != g_sl.lastFgFrameIndex + 1u);
        const bool shouldReset   = !g_sl.hasPrevFgFrame || g_sl.constants.reset || disjointFrame;

        const uint32_t mvRefW = g_sl.dlssgOpts.inputWidth ? g_sl.dlssgOpts.inputWidth : g_sl.dlssgOpts.outputWidth;
        const uint32_t mvRefH = g_sl.dlssgOpts.inputHeight ? g_sl.dlssgOpts.inputHeight : g_sl.dlssgOpts.outputHeight;

        UnifiedFrameGenDispatchDesc dispatch{};
        dispatch.commandBufferHandle = cmdBuffer;
        dispatch.colorTexture        = currentColor;
        dispatch.prevColorTexture    = g_sl.prevColorTex;
        dispatch.depthTexture        = g_sl.tags.depth;
        dispatch.motionTexture       = g_sl.tags.mvec;
        dispatch.uiTexture           = g_sl.tags.uiColor;
        dispatch.outputTexture       = g_sl.tags.outputColor;
        dispatch.jitterOffsetX       = g_sl.constants.jitterOffset.x;
        dispatch.jitterOffsetY       = g_sl.constants.jitterOffset.y;
        dispatch.depthReversed       = g_sl.constants.depthInverted;
        dispatch.shouldResetHistory  = shouldReset;

        unified_streamline_mv_to_pixels(
            mvRefW,
            mvRefH,
            g_sl.constants.mvecScale.x,
            g_sl.constants.mvecScale.y,
            false,
            &dispatch.motionVectorScaleX,
            &dispatch.motionVectorScaleY
        );

        if (backend && backend->dispatchFrameGen && g_sl.frameGenCtx) {
            if (!backend->dispatchFrameGen(g_sl.frameGenCtx, &dispatch)) {
                return SL_RESULT_ERROR_RUNTIME;
            }
        }

        g_sl.prevColorTex     = currentColor;
        g_sl.lastFgFrameIndex = frameIdx;
        g_sl.hasPrevFgFrame   = true;
        return SL_RESULT_OK;
    }

    return SL_RESULT_ERROR_FEATURE_MISSING;
}

SL_EXPORT sl_result_t slFreeResources(sl_feature_t feature, uint32_t viewportId) {
    (void)viewportId;
    if (!g_sl.initialized) return SL_RESULT_ERROR_NOT_INITIALIZED;
    destroy_feature_ctx(feature);
    return SL_RESULT_OK;
}

} /* extern "C" */
