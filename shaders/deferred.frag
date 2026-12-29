#include "common.glsl"
#define DEFERRED
#include "lighting.glsl"
#include "decode.glsl"
#if defined(PER_SAMPLE) || defined(UNIFORM_4X)
// Read-only stencil tests suppress invocations of the other lighting pass.
layout(early_fragment_tests) in;
#define MATERIAL_TEXTURE sampler2DMS
#else
#define MATERIAL_TEXTURE sampler2D
#endif
layout(binding=0) uniform MATERIAL_TEXTURE albedoMetal;
layout(binding=1) uniform MATERIAL_TEXTURE normalRough;
layout(binding=2) uniform MATERIAL_TEXTURE emission;
layout(binding=3) uniform MATERIAL_TEXTURE geometry;
layout(binding=4) uniform MATERIAL_TEXTURE depthMap;
layout(location=0) out vec4 result;
void main() {
    ivec2 pixel=ivec2(gl_FragCoord.xy);
#ifdef PER_SAMPLE
    int lane=gl_SampleID; // Forces sample-frequency execution, only in this variant.
#else
    const int lane=0;
#endif
    float depth=texelFetch(depthMap,pixel,lane).r;
    if(depth>=1.)discard; // Preserve the existing sky in every uncovered sample.
#ifdef UNIFORM_4X
    // All four samples have the same primitive. Window depth is affine in screen XY.
    // Average 1-depth to retain D24 precision far away. Material was shaded at pixel rate.
    float invDepth=.25*((1.-depth)+(1.-texelFetch(depthMap,pixel,1).r)+
                        (1.-texelFetch(depthMap,pixel,2).r)+(1.-texelFetch(depthMap,pixel,3).r));
    depth=1.-invDepth;
#else
    float invDepth=1.-depth;
#endif
    vec2 uv=shadingPoint()/uViewport;
    float z=uClip.x/(invDepth+depth*(uClip.x/uClip.y));
    vec3 world=uEye+transpose(mat3(uView))*viewPosition(uv,z);
    vec4 a=texelFetch(albedoMetal,pixel,lane);
    vec4 b=texelFetch(normalRough,pixel,lane);
    vec4 c=texelFetch(emission,pixel,lane);
    vec4 d=texelFetch(geometry,pixel,lane);
    vec3 base,n,geo;
    float rough,ao,fade;
    decodeSurface(a,b,c,d,base,n,geo,rough,ao,fade);
    // Inspect decoded values without lighting, transparent geometry, fog, or bloom.
    if(uMode>=10) {
        vec3 value=base;
        if(uMode==11)value=n*.5+.5;
        if(uMode==12)value=vec3(a.a,rough,ao);
        if(uMode==13)value=vec3(log(z/uClip.x)/log(uClip.y/uClip.x));
        if(uMode==14)value=c.rgb;
        result=vec4(value,1.);
        return;
    }
    result=illuminate(world,vec4(base,1.),n,geo,rough,a.a,ao,c.rgb,fade);
}
