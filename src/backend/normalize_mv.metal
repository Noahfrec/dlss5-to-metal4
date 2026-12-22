#include <metal_stdlib>
using namespace metal;

struct MvNormalizeParams {
    float2 scale;
    float2 bias;
    uint   debugHeatmap;
};

kernel void normalize_motion_vectors(
    texture2d<float, access::read>  inMotion  [[texture(0)]],
    texture2d<float, access::write> outMotion [[texture(1)]],
    constant MvNormalizeParams&     params    [[buffer(0)]],
    uint2                           gid       [[thread_position_in_grid]]
) {
    if (gid.x >= outMotion.get_width() || gid.y >= outMotion.get_height()) {
        return;
    }

    float2 mv = inMotion.read(gid).rg;
    float2 normalized = mv * params.scale + params.bias;

    if (params.debugHeatmap != 0u) {
        float2 vis = clamp(normalized * 0.1f + 0.5f, 0.0f, 1.0f);
        outMotion.write(float4(vis.x, vis.y, 0.0f, 1.0f), gid);
    } else {
        outMotion.write(float4(normalized.x, normalized.y, 0.0f, 1.0f), gid);
    }
}
