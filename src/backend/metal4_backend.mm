#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <simd/simd.h>

#include "unified_upscaler.h"

#include <cstring>

namespace {

MTLPixelFormat to_mtl_format(UnifiedPixelFormat fmt) {
    switch (fmt) {
        case UNIFIED_FORMAT_RGBA16_FLOAT: return MTLPixelFormatRGBA16Float;
        case UNIFIED_FORMAT_RGBA8_UNORM:  return MTLPixelFormatRGBA8Unorm;
        case UNIFIED_FORMAT_RG16_FLOAT:   return MTLPixelFormatRG16Float;
        case UNIFIED_FORMAT_R32_FLOAT:    return MTLPixelFormatR32Float;
        case UNIFIED_FORMAT_R16_FLOAT:    return MTLPixelFormatR16Float;
        case UNIFIED_FORMAT_R8_UNORM:     return MTLPixelFormatR8Unorm;
        default:                          return MTLPixelFormatRGBA16Float;
    }
}

struct API_AVAILABLE(macos(26.0)) Metal4UpscalerContext {
    id<MTLDevice> device = nil;
    id<MTL4Compiler> compiler = nil;
    id<MTL4FXTemporalScaler> scaler = nil;
};

struct API_AVAILABLE(macos(26.0)) Metal4DenoisedContext {
    id<MTLDevice> device = nil;
    id<MTL4Compiler> compiler = nil;
    id<MTL4FXTemporalDenoisedScaler> scaler = nil;
};

struct API_AVAILABLE(macos(26.0)) Metal4FrameGenContext {
    id<MTLDevice> device = nil;
    id<MTL4Compiler> compiler = nil;
    id<MTL4FXFrameInterpolator> interpolator = nil;
};

void* metal4_create_upscaler(const UnifiedUpscaleInitDesc* desc) {
    if (!desc || !desc->deviceHandle) return nullptr;

    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            id<MTLDevice> device = (__bridge id<MTLDevice>)desc->deviceHandle;
            if (![MTLFXTemporalScalerDescriptor supportsMetal4FX:device]) {
                return nullptr;
            }

            NSError* error = nil;
            MTL4CompilerDescriptor* compilerDesc = [MTL4CompilerDescriptor new];
            id<MTL4Compiler> compiler = [device newCompilerWithDescriptor:compilerDesc error:&error];
            if (!compiler || error != nil) return nullptr;

            MTLFXTemporalScalerDescriptor* scalerDesc = [MTLFXTemporalScalerDescriptor new];
            scalerDesc.colorTextureFormat            = to_mtl_format(desc->colorFormat);
            scalerDesc.depthTextureFormat            = to_mtl_format(desc->depthFormat);
            scalerDesc.motionTextureFormat           = to_mtl_format(desc->motionFormat);
            scalerDesc.outputTextureFormat           = to_mtl_format(desc->outputFormat);
            scalerDesc.inputWidth                    = desc->maxInputWidth;
            scalerDesc.inputHeight                   = desc->maxInputHeight;
            scalerDesc.outputWidth                   = desc->outputWidth;
            scalerDesc.outputHeight                  = desc->outputHeight;
            scalerDesc.autoExposureEnabled           = desc->autoExposure ? YES : NO;
            scalerDesc.reactiveMaskTextureEnabled    = desc->reactiveMaskEnabled ? YES : NO;
            scalerDesc.reactiveMaskTextureFormat     = to_mtl_format(desc->reactiveFormat);
            scalerDesc.inputContentPropertiesEnabled = desc->dynamicResolution ? YES : NO;
            scalerDesc.inputContentMinScale          = desc->minScaleFactor;
            scalerDesc.inputContentMaxScale          = desc->maxScaleFactor;

            id<MTL4FXTemporalScaler> scaler = [scalerDesc newTemporalScalerWithDevice:device compiler:compiler];
            if (!scaler) return nullptr;

            auto* ctx = new Metal4UpscalerContext();
            ctx->device   = device;
            ctx->compiler = compiler;
            ctx->scaler   = scaler;
            return ctx;
        }
    }
    return nullptr;
}

bool metal4_dispatch_upscaler(void* backendCtx, const UnifiedUpscaleDispatchDesc* desc) {
    if (!backendCtx || !desc || !desc->commandBufferHandle) return false;

    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            auto* ctx = static_cast<Metal4UpscalerContext*>(backendCtx);
            id<MTL4CommandBuffer> cmdBuf = (__bridge id<MTL4CommandBuffer>)desc->commandBufferHandle;

            ctx->scaler.colorTexture        = (__bridge id<MTLTexture>)desc->colorTexture;
            ctx->scaler.depthTexture        = (__bridge id<MTLTexture>)desc->depthTexture;
            ctx->scaler.motionTexture       = (__bridge id<MTLTexture>)desc->motionTexture;
            ctx->scaler.outputTexture       = (__bridge id<MTLTexture>)desc->outputTexture;
            ctx->scaler.exposureTexture     = desc->exposureTexture ? (__bridge id<MTLTexture>)desc->exposureTexture : nil;
            ctx->scaler.reactiveMaskTexture = desc->reactiveMaskTexture ? (__bridge id<MTLTexture>)desc->reactiveMaskTexture : nil;
            ctx->scaler.preExposure         = desc->preExposure;
            ctx->scaler.inputContentWidth   = desc->inputContentWidth;
            ctx->scaler.inputContentHeight  = desc->inputContentHeight;
            ctx->scaler.jitterOffsetX       = desc->jitterOffsetX;
            ctx->scaler.jitterOffsetY       = desc->jitterOffsetY;
            ctx->scaler.motionVectorScaleX  = desc->motionVectorScaleX;
            ctx->scaler.motionVectorScaleY  = desc->motionVectorScaleY;
            ctx->scaler.depthReversed       = desc->depthReversed ? YES : NO;
            ctx->scaler.reset               = desc->resetHistory ? YES : NO;

            [ctx->scaler encodeToCommandBuffer:cmdBuf];
            return true;
        }
    }
    return false;
}

void metal4_destroy_upscaler(void* backendCtx) {
    if (!backendCtx) return;
    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            delete static_cast<Metal4UpscalerContext*>(backendCtx);
        }
    }
}

void* metal4_create_denoised_upscaler(const UnifiedDenoisedUpscaleInitDesc* desc) {
    if (!desc || !desc->deviceHandle) return nullptr;

    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            id<MTLDevice> device = (__bridge id<MTLDevice>)desc->deviceHandle;
            if (![MTLFXTemporalDenoisedScalerDescriptor supportsMetal4FX:device]) {
                return nullptr;
            }

            NSError* error = nil;
            MTL4CompilerDescriptor* compilerDesc = [MTL4CompilerDescriptor new];
            id<MTL4Compiler> compiler = [device newCompilerWithDescriptor:compilerDesc error:&error];
            if (!compiler || error != nil) return nullptr;

            MTLFXTemporalDenoisedScalerDescriptor* d = [MTLFXTemporalDenoisedScalerDescriptor new];
            d.colorTextureFormat            = to_mtl_format(desc->colorFormat);
            d.depthTextureFormat            = to_mtl_format(desc->depthFormat);
            d.motionTextureFormat           = to_mtl_format(desc->motionFormat);
            d.diffuseAlbedoTextureFormat    = to_mtl_format(desc->diffuseAlbedoFormat);
            d.specularAlbedoTextureFormat   = to_mtl_format(desc->specularAlbedoFormat);
            d.normalTextureFormat           = to_mtl_format(desc->normalFormat);
            d.roughnessTextureFormat        = to_mtl_format(desc->roughnessFormat);
            d.outputTextureFormat           = to_mtl_format(desc->outputFormat);
            d.inputWidth                    = desc->maxInputWidth;
            d.inputHeight                   = desc->maxInputHeight;
            d.outputWidth                   = desc->outputWidth;
            d.outputHeight                  = desc->outputHeight;
            d.autoExposureEnabled           = desc->autoExposure ? YES : NO;
            d.inputContentPropertiesEnabled = desc->dynamicResolution ? YES : NO;
            d.inputContentMinScale          = desc->minScaleFactor;
            d.inputContentMaxScale          = desc->maxScaleFactor;

            id<MTL4FXTemporalDenoisedScaler> scaler =
                [d newTemporalDenoisedScalerWithDevice:device compiler:compiler];
            if (!scaler) return nullptr;

            auto* ctx = new Metal4DenoisedContext();
            ctx->device   = device;
            ctx->compiler = compiler;
            ctx->scaler   = scaler;
            return ctx;
        }
    }
    return nullptr;
}

bool metal4_dispatch_denoised_upscaler(void* backendCtx, const UnifiedDenoisedUpscaleDispatchDesc* desc) {
    if (!backendCtx || !desc || !desc->commandBufferHandle) return false;

    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            auto* ctx = static_cast<Metal4DenoisedContext*>(backendCtx);
            id<MTL4CommandBuffer> cmdBuf = (__bridge id<MTL4CommandBuffer>)desc->commandBufferHandle;

            simd_float4x4 worldToView{};
            simd_float4x4 viewToClip{};
            std::memcpy(&worldToView, desc->worldToViewMatrix, sizeof(simd_float4x4));
            std::memcpy(&viewToClip, desc->viewToClipMatrix, sizeof(simd_float4x4));

            ctx->scaler.colorTexture          = (__bridge id<MTLTexture>)desc->colorTexture;
            ctx->scaler.depthTexture          = (__bridge id<MTLTexture>)desc->depthTexture;
            ctx->scaler.motionTexture         = (__bridge id<MTLTexture>)desc->motionTexture;
            ctx->scaler.diffuseAlbedoTexture  = (__bridge id<MTLTexture>)desc->diffuseAlbedoTexture;
            ctx->scaler.specularAlbedoTexture = (__bridge id<MTLTexture>)desc->specularAlbedoTexture;
            ctx->scaler.normalTexture         = (__bridge id<MTLTexture>)desc->normalTexture;
            ctx->scaler.roughnessTexture      = (__bridge id<MTLTexture>)desc->roughnessTexture;
            ctx->scaler.exposureTexture       = desc->exposureTexture ? (__bridge id<MTLTexture>)desc->exposureTexture : nil;
            ctx->scaler.outputTexture         = (__bridge id<MTLTexture>)desc->outputTexture;
            ctx->scaler.inputContentWidth     = desc->inputContentWidth;
            ctx->scaler.inputContentHeight    = desc->inputContentHeight;
            ctx->scaler.jitterOffsetX         = desc->jitterOffsetX;
            ctx->scaler.jitterOffsetY         = desc->jitterOffsetY;
            ctx->scaler.motionVectorScaleX    = desc->motionVectorScaleX;
            ctx->scaler.motionVectorScaleY    = desc->motionVectorScaleY;
            ctx->scaler.worldToViewMatrix     = worldToView;
            ctx->scaler.viewToClipMatrix      = viewToClip;
            ctx->scaler.depthReversed         = desc->depthReversed ? YES : NO;
            ctx->scaler.reset                 = desc->resetHistory ? YES : NO;

            [ctx->scaler encodeToCommandBuffer:cmdBuf];
            return true;
        }
    }
    return false;
}

void metal4_destroy_denoised_upscaler(void* backendCtx) {
    if (!backendCtx) return;
    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            delete static_cast<Metal4DenoisedContext*>(backendCtx);
        }
    }
}

void* metal4_create_frame_gen(const UnifiedFrameGenInitDesc* desc) {
    if (!desc || !desc->deviceHandle) return nullptr;

    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            id<MTLDevice> device = (__bridge id<MTLDevice>)desc->deviceHandle;
            if (![MTLFXFrameInterpolatorDescriptor supportsMetal4FX:device]) {
                return nullptr;
            }

            NSError* error = nil;
            MTL4CompilerDescriptor* compilerDesc = [MTL4CompilerDescriptor new];
            id<MTL4Compiler> compiler = [device newCompilerWithDescriptor:compilerDesc error:&error];
            if (!compiler || error != nil) return nullptr;

            MTLFXFrameInterpolatorDescriptor* fiDesc = [MTLFXFrameInterpolatorDescriptor new];
            fiDesc.colorTextureFormat  = to_mtl_format(desc->colorFormat);
            fiDesc.depthTextureFormat  = to_mtl_format(desc->depthFormat);
            fiDesc.motionTextureFormat = to_mtl_format(desc->motionFormat);
            fiDesc.outputTextureFormat = to_mtl_format(desc->outputFormat);
            fiDesc.uiTextureFormat     = to_mtl_format(desc->uiFormat);
            fiDesc.inputWidth          = desc->inputWidth;
            fiDesc.inputHeight         = desc->inputHeight;
            fiDesc.outputWidth         = desc->outputWidth;
            fiDesc.outputHeight        = desc->outputHeight;

            if (desc->linkedUpscalerContext) {
                auto* upscalerCtx = static_cast<Metal4UpscalerContext*>(desc->linkedUpscalerContext);
                fiDesc.scaler = upscalerCtx->scaler;
            }

            id<MTL4FXFrameInterpolator> interpolator =
                [fiDesc newFrameInterpolatorWithDevice:device compiler:compiler];
            if (!interpolator) return nullptr;

            auto* ctx = new Metal4FrameGenContext();
            ctx->device       = device;
            ctx->compiler     = compiler;
            ctx->interpolator = interpolator;
            return ctx;
        }
    }
    return nullptr;
}

bool metal4_dispatch_frame_gen(void* backendCtx, const UnifiedFrameGenDispatchDesc* desc) {
    if (!backendCtx || !desc || !desc->commandBufferHandle) return false;

    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            auto* ctx = static_cast<Metal4FrameGenContext*>(backendCtx);
            id<MTL4CommandBuffer> cmdBuf = (__bridge id<MTL4CommandBuffer>)desc->commandBufferHandle;

            ctx->interpolator.colorTexture       = (__bridge id<MTLTexture>)desc->colorTexture;
            ctx->interpolator.prevColorTexture   = desc->prevColorTexture ? (__bridge id<MTLTexture>)desc->prevColorTexture : nil;
            ctx->interpolator.depthTexture       = (__bridge id<MTLTexture>)desc->depthTexture;
            ctx->interpolator.motionTexture      = (__bridge id<MTLTexture>)desc->motionTexture;
            ctx->interpolator.uiTexture          = desc->uiTexture ? (__bridge id<MTLTexture>)desc->uiTexture : nil;
            ctx->interpolator.outputTexture      = (__bridge id<MTLTexture>)desc->outputTexture;
            ctx->interpolator.jitterOffsetX      = desc->jitterOffsetX;
            ctx->interpolator.jitterOffsetY      = desc->jitterOffsetY;
            ctx->interpolator.motionVectorScaleX = desc->motionVectorScaleX;
            ctx->interpolator.motionVectorScaleY = desc->motionVectorScaleY;
            ctx->interpolator.depthReversed      = desc->depthReversed ? YES : NO;
            ctx->interpolator.shouldResetHistory = desc->shouldResetHistory ? YES : NO;

            [ctx->interpolator encodeToCommandBuffer:cmdBuf];
            return true;
        }
    }
    return false;
}

void metal4_destroy_frame_gen(void* backendCtx) {
    if (!backendCtx) return;
    if (@available(macOS 26.0, *)) {
        @autoreleasepool {
            delete static_cast<Metal4FrameGenContext*>(backendCtx);
        }
    }
}

const UnifiedBackendOps g_metal4Ops = {
    &metal4_create_upscaler,
    &metal4_dispatch_upscaler,
    &metal4_destroy_upscaler,
    &metal4_create_denoised_upscaler,
    &metal4_dispatch_denoised_upscaler,
    &metal4_destroy_denoised_upscaler,
    &metal4_create_frame_gen,
    &metal4_dispatch_frame_gen,
    &metal4_destroy_frame_gen
};

} /* namespace */

extern "C" __attribute__((visibility("default")))
const UnifiedBackendOps* unified_get_metal4_backend(void) {
    return &g_metal4Ops;
}
