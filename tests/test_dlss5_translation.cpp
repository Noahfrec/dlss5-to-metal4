#include "sl_abi.h"
#include "unified_upscaler.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#define ASSERT_TRUE(cond)                                                          \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                          \
        }                                                                          \
    } while (0)

#define ASSERT_NEAR(a, b, eps) ASSERT_TRUE(std::fabs((a) - (b)) <= (eps))

namespace {

struct MockState {
    int createUpscalerCalls = 0;
    int dispatchUpscalerCalls = 0;
    int destroyUpscalerCalls = 0;
    int createDenoisedCalls = 0;
    int dispatchDenoisedCalls = 0;
    int destroyDenoisedCalls = 0;
    int createFgCalls = 0;
    int dispatchFgCalls = 0;
    int destroyFgCalls = 0;

    UnifiedUpscaleInitDesc lastInit{};
    UnifiedUpscaleDispatchDesc lastDispatch{};
    UnifiedDenoisedUpscaleInitDesc lastDenoisedInit{};
    UnifiedDenoisedUpscaleDispatchDesc lastDenoisedDispatch{};
    UnifiedFrameGenInitDesc lastFgInit{};
    UnifiedFrameGenDispatchDesc lastFgDispatch{};
};

MockState g_mock;

void* mock_create_upscaler(const UnifiedUpscaleInitDesc* desc) {
    g_mock.createUpscalerCalls++;
    g_mock.lastInit = *desc;
    return reinterpret_cast<void*>(0x1001);
}

bool mock_dispatch_upscaler(void* ctx, const UnifiedUpscaleDispatchDesc* desc) {
    ASSERT_TRUE(ctx == reinterpret_cast<void*>(0x1001));
    g_mock.dispatchUpscalerCalls++;
    g_mock.lastDispatch = *desc;
    return true;
}

void mock_destroy_upscaler(void* ctx) {
    ASSERT_TRUE(ctx == reinterpret_cast<void*>(0x1001));
    g_mock.destroyUpscalerCalls++;
}

void* mock_create_denoised(const UnifiedDenoisedUpscaleInitDesc* desc) {
    g_mock.createDenoisedCalls++;
    g_mock.lastDenoisedInit = *desc;
    return reinterpret_cast<void*>(0x2002);
}

bool mock_dispatch_denoised(void* ctx, const UnifiedDenoisedUpscaleDispatchDesc* desc) {
    ASSERT_TRUE(ctx == reinterpret_cast<void*>(0x2002));
    g_mock.dispatchDenoisedCalls++;
    g_mock.lastDenoisedDispatch = *desc;
    return true;
}

void mock_destroy_denoised(void* ctx) {
    ASSERT_TRUE(ctx == reinterpret_cast<void*>(0x2002));
    g_mock.destroyDenoisedCalls++;
}

void* mock_create_fg(const UnifiedFrameGenInitDesc* desc) {
    g_mock.createFgCalls++;
    g_mock.lastFgInit = *desc;
    return reinterpret_cast<void*>(0x3003);
}

bool mock_dispatch_fg(void* ctx, const UnifiedFrameGenDispatchDesc* desc) {
    ASSERT_TRUE(ctx == reinterpret_cast<void*>(0x3003));
    g_mock.dispatchFgCalls++;
    g_mock.lastFgDispatch = *desc;
    return true;
}

void mock_destroy_fg(void* ctx) {
    ASSERT_TRUE(ctx == reinterpret_cast<void*>(0x3003));
    g_mock.destroyFgCalls++;
}

const UnifiedBackendOps g_mockOps = {
    &mock_create_upscaler,
    &mock_dispatch_upscaler,
    &mock_destroy_upscaler,
    &mock_create_denoised,
    &mock_dispatch_denoised,
    &mock_destroy_denoised,
    &mock_create_fg,
    &mock_dispatch_fg,
    &mock_destroy_fg
};

void test_feature_support_and_presets() {
    ASSERT_TRUE(slIsFeatureSupported(SL_FEATURE_DLSS, nullptr) == SL_RESULT_OK);
    ASSERT_TRUE(slIsFeatureSupported(SL_FEATURE_DLSS_RR, nullptr) == SL_RESULT_OK);
    ASSERT_TRUE(slIsFeatureSupported(SL_FEATURE_DLSS_G, nullptr) == SL_RESULT_OK);
    /* Omitted feature IDs (such as 3D-Guided Neural Rendering) report missing */
    ASSERT_TRUE(slIsFeatureSupported(2000u, nullptr) == SL_RESULT_ERROR_FEATURE_MISSING);

    sl_dlss_options_t opts{};
    opts.outputWidth  = 3840;
    opts.outputHeight = 2160;
    sl_dlss_optimal_settings_t settings{};

    opts.mode = SL_DLSS_MODE_MAX_PERFORMANCE;
    ASSERT_TRUE(slDLSSGetOptimalSettings(&opts, &settings) == SL_RESULT_OK);
    ASSERT_TRUE(settings.optimalRenderWidth == 1920 && settings.optimalRenderHeight == 1080);

    opts.mode = SL_DLSS_MODE_MAX_QUALITY;
    ASSERT_TRUE(slDLSSGetOptimalSettings(&opts, &settings) == SL_RESULT_OK);
    ASSERT_TRUE(settings.optimalRenderWidth == 2560 && settings.optimalRenderHeight == 1440);

    opts.mode = SL_DLSS_MODE_DLAA;
    ASSERT_TRUE(slDLSSGetOptimalSettings(&opts, &settings) == SL_RESULT_OK);
    ASSERT_TRUE(settings.optimalRenderWidth == 3840 && settings.optimalRenderHeight == 2160);
}

void test_dlss_sr_translation() {
    g_mock = MockState{};
    unified_register_backend(&g_mockOps);

    int fakeDevice = 1, fakeCmd = 2, fakeIn = 3, fakeOut = 4, fakeDepth = 5, fakeMv = 6, fakeReactive = 7;

    sl_preferences_t pref{};
    ASSERT_TRUE(slInit(&pref, 21401) == SL_RESULT_OK);
    ASSERT_TRUE(slSetD3DDevice(&fakeDevice) == SL_RESULT_OK);

    const sl_frame_token_t* token = nullptr;
    uint32_t frameIdx = 10;
    ASSERT_TRUE(slGetNewFrameToken(&token, &frameIdx) == SL_RESULT_OK);

    sl_constants_t constants{};
    constants.jitterOffset  = {0.25f, -0.375f};
    /* Pixel-space MVs in Streamline pass {1/W, 1/H} -> normalizes back to {1, 1} for MetalFX */
    constants.mvecScale     = {1.0f / 1600.0f, 1.0f / 900.0f};
    constants.depthInverted = true;
    constants.reset         = true;
    ASSERT_TRUE(slSetConstants(&constants, token, 0) == SL_RESULT_OK);

    sl_dlss_options_t dlssOpts{};
    dlssOpts.mode            = SL_DLSS_MODE_MAX_PERFORMANCE;
    dlssOpts.outputWidth     = 3840;
    dlssOpts.outputHeight    = 2160;
    dlssOpts.colorBuffersHDR = true;
    dlssOpts.useAutoExposure = true;
    dlssOpts.preExposure     = 1.5f;
    ASSERT_TRUE(slDLSSSetOptions(0, &dlssOpts) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.createUpscalerCalls == 1);
    ASSERT_TRUE(g_mock.lastInit.maxInputWidth == 1920 && g_mock.lastInit.maxInputHeight == 1080);

    sl_resource_t rIn{&fakeIn, 1920, 1080, 0};
    sl_resource_t rOut{&fakeOut, 3840, 2160, 0};
    sl_resource_t rDepth{&fakeDepth, 1920, 1080, 0};
    sl_resource_t rMv{&fakeMv, 1920, 1080, 0};
    sl_resource_t rReact{&fakeReactive, 1920, 1080, 0};

    sl_resource_tag_t tags[] = {
        {&rIn,    SL_BUFFER_SCALING_INPUT_COLOR,  {0, 0, 1600, 900}}, /* Dynamic res subrect */
        {&rOut,   SL_BUFFER_SCALING_OUTPUT_COLOR, {0, 0, 3840, 2160}},
        {&rDepth, SL_BUFFER_DEPTH,                {0, 0, 1600, 900}},
        {&rMv,    SL_BUFFER_MVEC,                 {0, 0, 1600, 900}},
        {&rReact, SL_BUFFER_REACTIVE_MASK,        {0, 0, 1600, 900}}
    };
    ASSERT_TRUE(slSetTag(0, tags, 5, &fakeCmd) == SL_RESULT_OK);

    ASSERT_TRUE(slEvaluateFeature(SL_FEATURE_DLSS, token, nullptr, 0, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.dispatchUpscalerCalls == 1);
    ASSERT_TRUE(g_mock.lastDispatch.inputContentWidth == 1600);
    ASSERT_TRUE(g_mock.lastDispatch.inputContentHeight == 900);
    ASSERT_NEAR(g_mock.lastDispatch.motionVectorScaleX, 1.0f, 1e-4f);
    ASSERT_NEAR(g_mock.lastDispatch.motionVectorScaleY, 1.0f, 1e-4f);
    ASSERT_NEAR(g_mock.lastDispatch.preExposure, 1.5f, 1e-5f);
    ASSERT_TRUE(g_mock.lastDispatch.reactiveMaskTexture == &fakeReactive);
    ASSERT_TRUE(g_mock.lastDispatch.depthReversed == true);
    ASSERT_TRUE(g_mock.lastDispatch.resetHistory == true);

    ASSERT_TRUE(slShutdown() == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.destroyUpscalerCalls == 1);
}

void test_dlss_rr_translation() {
    g_mock = MockState{};
    unified_register_backend(&g_mockOps);

    int fakeDevice = 1, fakeCmd = 2, fakeIn = 3, fakeOut = 4, fakeDepth = 5, fakeMv = 6;
    int fakeDiff = 7, fakeSpec = 8, fakeNorm = 9, fakeRough = 10;

    sl_preferences_t pref{};
    ASSERT_TRUE(slInit(&pref, 21401) == SL_RESULT_OK);
    ASSERT_TRUE(slSetD3DDevice(&fakeDevice) == SL_RESULT_OK);

    const sl_frame_token_t* token = nullptr;
    ASSERT_TRUE(slGetNewFrameToken(&token, nullptr) == SL_RESULT_OK);

    sl_constants_t constants{};
    constants.mvecScale = {1.0f, 1.0f}; /* UV-space MVs -> scales to {W, H} */
    constants.worldToView[0]      = 1.0f;
    constants.worldToView[5]      = 1.0f;
    constants.worldToView[10]     = 1.0f;
    constants.worldToView[15]     = 1.0f;
    constants.cameraViewToClip[0] = 2.0f;
    ASSERT_TRUE(slSetConstants(&constants, token, 0) == SL_RESULT_OK);

    sl_dlssd_options_t rrOpts{};
    rrOpts.mode            = SL_DLSS_MODE_MAX_QUALITY;
    rrOpts.outputWidth     = 3840;
    rrOpts.outputHeight    = 2160;
    rrOpts.colorBuffersHDR = true;
    ASSERT_TRUE(slDLSSDSetOptions(0, &rrOpts) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.createDenoisedCalls == 1);

    sl_resource_t rIn{&fakeIn, 2560, 1440, 0};
    sl_resource_t rOut{&fakeOut, 3840, 2160, 0};
    sl_resource_t rDepth{&fakeDepth, 2560, 1440, 0};
    sl_resource_t rMv{&fakeMv, 2560, 1440, 0};
    sl_resource_t rDiff{&fakeDiff, 2560, 1440, 0};
    sl_resource_t rSpec{&fakeSpec, 2560, 1440, 0};
    sl_resource_t rNorm{&fakeNorm, 2560, 1440, 0};
    sl_resource_t rRough{&fakeRough, 2560, 1440, 0};

    sl_resource_tag_t tags[] = {
        {&rIn,    SL_BUFFER_SCALING_INPUT_COLOR,  {0, 0, 2560, 1440}},
        {&rOut,   SL_BUFFER_SCALING_OUTPUT_COLOR, {0, 0, 3840, 2160}},
        {&rDepth, SL_BUFFER_DEPTH,                {0, 0, 2560, 1440}},
        {&rMv,    SL_BUFFER_MVEC,                 {0, 0, 2560, 1440}},
        {&rDiff,  SL_BUFFER_DIFFUSE_ALBEDO,       {0, 0, 2560, 1440}},
        {&rSpec,  SL_BUFFER_SPECULAR_ALBEDO,      {0, 0, 2560, 1440}},
        {&rNorm,  SL_BUFFER_NORMALS,              {0, 0, 2560, 1440}},
        {&rRough, SL_BUFFER_ROUGHNESS,            {0, 0, 2560, 1440}}
    };
    ASSERT_TRUE(slSetTag(0, tags, 8, &fakeCmd) == SL_RESULT_OK);

    ASSERT_TRUE(slEvaluateFeature(SL_FEATURE_DLSS_RR, token, nullptr, 0, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.dispatchDenoisedCalls == 1);
    ASSERT_TRUE(g_mock.lastDenoisedDispatch.diffuseAlbedoTexture == &fakeDiff);
    ASSERT_TRUE(g_mock.lastDenoisedDispatch.specularAlbedoTexture == &fakeSpec);
    ASSERT_TRUE(g_mock.lastDenoisedDispatch.normalTexture == &fakeNorm);
    ASSERT_TRUE(g_mock.lastDenoisedDispatch.roughnessTexture == &fakeRough);
    ASSERT_NEAR(g_mock.lastDenoisedDispatch.viewToClipMatrix[0], 2.0f, 1e-5f);
    ASSERT_NEAR(g_mock.lastDenoisedDispatch.motionVectorScaleX, 2560.0f, 1e-4f);
    ASSERT_NEAR(g_mock.lastDenoisedDispatch.motionVectorScaleY, 1440.0f, 1e-4f);

    ASSERT_TRUE(slFreeResources(SL_FEATURE_DLSS_RR, 0) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.destroyDenoisedCalls == 1);
    ASSERT_TRUE(slShutdown() == SL_RESULT_OK);
}

void test_dlss_fg_mfg_clamping() {
    g_mock = MockState{};
    unified_register_backend(&g_mockOps);

    int fakeDevice = 1, fakeCmd = 2;
    int color0 = 10, color1 = 11, color2 = 12, depth = 13, mv = 14, ui = 15, out = 16;

    sl_preferences_t pref{};
    ASSERT_TRUE(slInit(&pref, 21401) == SL_RESULT_OK);
    ASSERT_TRUE(slSetD3DDevice(&fakeDevice) == SL_RESULT_OK);

    sl_dlssg_options_t fgOpts{};
    fgOpts.mode                = SL_DLSSG_MODE_ON;
    fgOpts.numFramesToGenerate = 3; /* DLSS 4/5 4x Multi-Frame Gen request */
    fgOpts.inputWidth          = 1920;
    fgOpts.inputHeight         = 1080;
    fgOpts.outputWidth         = 3840;
    fgOpts.outputHeight        = 2160;
    fgOpts.colorBuffersHDR     = true;
    ASSERT_TRUE(slDLSSGSetOptions(0, &fgOpts) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.createFgCalls == 1);
    ASSERT_TRUE(g_mock.lastFgInit.effectiveInterpolatedFrames == 1);

    sl_dlssg_state_t state{};
    ASSERT_TRUE(slDLSSGGetState(0, &state) == SL_RESULT_OK);
    ASSERT_TRUE(state.maxNumFramesToGenerate == 1);
    ASSERT_TRUE(state.numFramesActuallyPresented == 2);

    sl_resource_t rColor0{&color0, 3840, 2160, 0};
    sl_resource_t rColor1{&color1, 3840, 2160, 0};
    sl_resource_t rColor2{&color2, 3840, 2160, 0};
    sl_resource_t rDepth{&depth, 1920, 1080, 0};
    sl_resource_t rMv{&mv, 1920, 1080, 0};
    sl_resource_t rUi{&ui, 3840, 2160, 0};
    sl_resource_t rOut{&out, 3840, 2160, 0};

    const sl_frame_token_t* token = nullptr;
    uint32_t f0 = 100, f1 = 101, f2 = 105;

    /* Frame 100 (first frame -> forces shouldResetHistory = true) */
    ASSERT_TRUE(slGetNewFrameToken(&token, &f0) == SL_RESULT_OK);
    sl_constants_t constants{};
    constants.mvecScale = {1.0f / 1920.0f, 1.0f / 1080.0f};
    ASSERT_TRUE(slSetConstants(&constants, token, 0) == SL_RESULT_OK);

    sl_resource_tag_t tags0[] = {
        {&rColor0, SL_BUFFER_HUDLESS_COLOR,        {0, 0, 3840, 2160}},
        {&rDepth,  SL_BUFFER_DEPTH,                {0, 0, 1920, 1080}},
        {&rMv,     SL_BUFFER_MVEC,                 {0, 0, 1920, 1080}},
        {&rUi,     SL_BUFFER_UI_COLOR_AND_ALPHA,   {0, 0, 3840, 2160}},
        {&rOut,    SL_BUFFER_SCALING_OUTPUT_COLOR, {0, 0, 3840, 2160}}
    };
    ASSERT_TRUE(slSetTag(0, tags0, 5, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(slEvaluateFeature(SL_FEATURE_DLSS_G, token, nullptr, 0, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.lastFgDispatch.shouldResetHistory == true);
    ASSERT_TRUE(g_mock.lastFgDispatch.uiTexture == &ui);

    /* Frame 101 (sequential -> shouldResetHistory = false) */
    ASSERT_TRUE(slGetNewFrameToken(&token, &f1) == SL_RESULT_OK);
    sl_resource_tag_t tag1{&rColor1, SL_BUFFER_HUDLESS_COLOR, {0, 0, 3840, 2160}};
    ASSERT_TRUE(slSetTag(0, &tag1, 1, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(slEvaluateFeature(SL_FEATURE_DLSS_G, token, nullptr, 0, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.lastFgDispatch.shouldResetHistory == false);
    ASSERT_TRUE(g_mock.lastFgDispatch.prevColorTexture == &color0);
    ASSERT_TRUE(g_mock.lastFgDispatch.colorTexture == &color1);

    /* Frame 105 (disjoint frame jump -> must reset history) */
    ASSERT_TRUE(slGetNewFrameToken(&token, &f2) == SL_RESULT_OK);
    sl_resource_tag_t tag2{&rColor2, SL_BUFFER_HUDLESS_COLOR, {0, 0, 3840, 2160}};
    ASSERT_TRUE(slSetTag(0, &tag2, 1, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(slEvaluateFeature(SL_FEATURE_DLSS_G, token, nullptr, 0, &fakeCmd) == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.lastFgDispatch.shouldResetHistory == true);

    ASSERT_TRUE(slShutdown() == SL_RESULT_OK);
    ASSERT_TRUE(g_mock.destroyFgCalls == 1);
}

} /* namespace */

int main() {
    test_feature_support_and_presets();
    test_dlss_sr_translation();
    test_dlss_rr_translation();
    test_dlss_fg_mfg_clamping();
    std::printf("ALL DLSS 5 -> METAL 4 TRANSLATION TESTS PASSED\n");
    return 0;
}
