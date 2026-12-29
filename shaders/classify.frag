#include "common.glsl"
// No early_fragment_tests here. A discard MUST cancel the stencil update.
// A single invocation covers all four samples of the full-screen triangle.
layout(binding=12) uniform usampler2DMS ownership;
uniform bool uInspect;
layout(binding=4) uniform sampler2DMS cameraDepth;
uniform vec4 uShadow[SHADOW_SLOTS]; // View-space center and influence radius.
uniform int uShadowCount;
uniform float uFaceSize;
// Estimate the footprint on the local shadow map. A pixel that spans one cube
// texel or more can straddle a shadow even on one continuous triangle.
bool protectLocal(ivec2 p) {
    if(uShadowCount==0)return false;
    float invD=0.;
    for(int i=0;i<4;++i)invD+=1.-texelFetch(cameraDepth,p,i).r;
    invD*=.25;
    float z=uClip.x/(invD+(1.-invD)*(uClip.x/uClip.y));
    vec3 at=viewPosition((vec2(p)+.5)/uViewport,z);
    float footprint=z*uTanHalf.y*uFaceSize/uViewport.y;
    for(int i=0;i<uShadowCount;++i) {
        vec3 delta=uShadow[i].xyz-at;
        float radius=min(footprint,uShadow[i].w);
        if(dot(delta,delta)<radius*radius)return true;
    }
    return false;
}
layout(location=0) out vec4 color;
void main() {
    ivec2 p=ivec2(gl_FragCoord.xy);
    uvec4 ids=uvec4(texelFetch(ownership,p,0).r,texelFetch(ownership,p,1).r,
                    texelFetch(ownership,p,2).r,texelFetch(ownership,p,3).r);
    bool same=all(equal(ids,ids.xxxx));
    bool guarded=same&&ids.x!=0u&&protectLocal(p);
    if(!uInspect) {
        if(same&&!guarded)discard;
        return; // Color writes are masked, only the independent stencil is updated.
    }
    bool sky=any(equal(ids,uvec4(0)));
    vec3 value=same?(sky?vec3(.003,.006,.013):vec3(.018,.117,.155)):
                    (sky?vec3(.96,.126,.233):vec3(1.,.5,.051));
    color=vec4(guarded?vec3(.055,1.,.422):value,1.);
}
