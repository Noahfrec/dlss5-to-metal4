# dlss5-to-metal4

A lightweight C/C++/Objective-C++ translation layer that intercepts **NVIDIA DLSS 5** via **Streamline** (`sl.interposer.dll`) and routes Super Resolution, Ray Reconstruction, and Frame Generation calls to Apple **Metal 4 / MetalFX** (`MTL4FXTemporalScaler`, `MTL4FXTemporalDenoisedScaler`, and `MTL4FXFrameInterpolator`).

Built around the same shared `unified_upscaler.h` abstraction used by `xess3-to-metal4` and `fsr4-to-metal4`, so all three upscaler frontends share one Metal 4 backend.

> **Scope Note:** DLSS 5 **3D-Guided Neural Rendering** is intentionally omitted; queries for unsupported feature IDs cleanly return `SL_RESULT_ERROR_FEATURE_MISSING`.

## Translation Mapping

| NVIDIA DLSS 5 / Streamline Feature | Intercepted Entry Points / Feature IDs | Apple Metal 4 Counterpart |
| :--- | :--- | :--- |
| **DLSS Super Resolution / DLAA** | `SL_FEATURE_DLSS`, `slDLSSSetOptions`, `slEvaluateFeature` | `MTL4FXTemporalScaler` |
| **DLSS Ray Reconstruction** | `SL_FEATURE_DLSS_RR`, `slDLSSDSetOptions` (G-buffers & camera matrices) | `MTL4FXTemporalDenoisedScaler` |
| **DLSS Frame Generation** | `SL_FEATURE_DLSS_G`, `slDLSSGSetOptions` (HUD-less color & UI overlay) | `MTL4FXFrameInterpolator` |
| **DLSS Multi-Frame Gen (3x/4x)** | `numFramesToGenerate` greater than `1` | Clamped to `1` generated frame (`2` presented) to match MetalFX |
| **Streamline UV Motion Vectors** | `sl_constants_t::mvecScale`, `depthInverted`, `sl_resource_tag_t::extent` | Normalized via `normalizer.cpp` & `normalize_mv.metal` |

## What CI Verifies Automatically
Every push runs `.github/workflows/ci.yml` using a SHA-256-compatible `git clone`:
1. **Linux (`ubuntu-latest`)**: Compiles the shared core, `sl.interposer` shim, and test suite with `-Wall -Wextra -Werror`, then runs `ctest` to verify feature support reporting, optimal resolution presets, Streamline UV-to-pixel motion vector conversion, Ray Reconstruction G-buffer/matrix passthrough, and Multi-Frame Generation clamping.

## Local Build (macOS 26+ / Apple Silicon)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
