// 合成XFBの検証用。原作の素材・シェーダーは含まない。
#include <metal_stdlib>
using namespace metal;
struct PreviewVertex { float4 position [[position]]; float2 uv; };
vertex PreviewVertex orre_preview_vertex(uint index [[vertex_id]],constant float2 &scale [[buffer(0)]]) {
    const float2 positions[4]={float2(-1,-1),float2(1,-1),float2(-1,1),float2(1,1)};
    const float2 coords[4]={float2(0,1),float2(1,1),float2(0,0),float2(1,0)};
    PreviewVertex result; result.position=float4(positions[index]*scale,0,1); result.uv=coords[index]; return result;
}
fragment float4 orre_preview_fragment(PreviewVertex in [[stage_in]],texture2d<float> source [[texture(0)]]) {
    constexpr sampler sampling(coord::normalized,address::clamp_to_edge,filter::nearest);
    return source.sample(sampling,in.uv);
}
