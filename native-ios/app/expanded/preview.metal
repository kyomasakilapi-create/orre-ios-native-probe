// Self-authored fixture shader. No game data or runtime shader compilation.
#include <metal_stdlib>
using namespace metal;
struct ProbeVertex { float4 position; float4 color; };
struct ProbeUniforms { float4x4 mvp; float4 tint; };
struct RasterVertex { float4 position [[position]]; float4 color; };
vertex RasterVertex probe_vertex(uint index [[vertex_id]],
                                const device ProbeVertex *vertices [[buffer(0)]],
                                constant ProbeUniforms &uniforms [[buffer(1)]]) {
    RasterVertex result;
    result.position = uniforms.mvp * vertices[index].position;
    result.color = vertices[index].color * uniforms.tint;
    return result;
}
fragment float4 probe_fragment(RasterVertex in [[stage_in]]) { return in.color; }
