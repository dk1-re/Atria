// Shared glTF sampling. Both raster paths use the same gradients, alpha test,
// tangent frame and floor transform. The deferred pass stores only opaque draws.
layout(early_fragment_tests) in;
layout(binding=11) uniform usampler2D owner;
layout(binding=12) uniform usampler2DMS ownerMS;
uniform int uOwnerSamples;
#ifdef INDIRECT
flat in uint vFirstTriangle;
#define uFirstTriangle vFirstTriangle
#else
uniform uint uFirstTriangle;
#endif
layout(binding=0) uniform sampler2D baseMap;
layout(binding=1) uniform sampler2D metalRoughMap;
layout(binding=2) uniform sampler2D normalMap;
layout(binding=3) uniform sampler2D aoMap;
layout(binding=4) uniform sampler2D emissiveMap;
uniform vec4 uBase,uFactors;
uniform vec3 uEmit;
uniform int uMaps;
#ifdef BASE_ONLY
#define MATERIAL_MAPS (uMaps & 1)
#else
#define MATERIAL_MAPS uMaps
#endif
uniform bool uFloor,uNormal;
#ifdef INDIRECT
flat in vec3 vTint,vFloorCenter;
#define uFloorCenter vFloorCenter
#else
uniform vec3 uFloorCenter;
#endif
uniform float uCutoff;
in vec3 vWorld;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUV;
#ifdef EDGE_MATERIAL
#include "edge_material.glsl"
#endif
struct Material {
    vec4 base;
    vec3 normal,geometric,emit;
    float metal,rough,ao,floorFade;
    vec3 world;
};
Material sampleMaterial() {
    // Pin derivatives to the fragment quad before any per-light divergence.
    vec2 dx=dFdxFine(vUV),dy=dFdyFine(vUV);
    vec2 uv=vUV;vec3 world=vWorld,vertexNormal=vNormal;vec4 tangent=vTangent;
    // Evaluate derivatives before discarding a non-owner helper invocation.
    // In 4x mode retain every winning sample without forcing sample shading.
    gl_SampleMask[0]=-1;
    if(uOwnerSamples!=0) {
        uint token=uFirstTriangle+uint(gl_PrimitiveID);
        ivec2 xy=ivec2(gl_FragCoord.xy);
        if(uOwnerSamples==1) {
            if(texelFetch(owner,xy,0).r!=token)discard;
#ifdef EDGE_MATERIAL
            if(thinPrimitive(xy,token))edgeMaterial(1,token,world,vertexNormal,tangent,uv,dx,dy);
#endif
        } else {
            int mask=0;
            for(int i=0;i<uOwnerSamples;++i)
                if(texelFetch(ownerMS,xy,i).r==token)mask|=1<<i;
            if(mask==0)discard;
            gl_SampleMask[0]=mask;
#ifdef EDGE_MATERIAL
            if(mask!=15)edgeMaterial(mask,token,world,vertexNormal,tangent,uv,dx,dy);
#endif
        }
    }
    vec4 base=uBase;
#ifdef INDIRECT
    base.rgb*=vTint;
#endif
    if((MATERIAL_MAPS&1)!=0) base*=textureGrad(baseMap,uv,dx,dy);
    if(uOwnerSamples==0&&uCutoff>=0.&&base.a<uCutoff)discard;
    vec3 n=normalize(vertexNormal);
    if(!gl_FrontFacing) n=-n;
    if(uNormal&&(MATERIAL_MAPS&4)!=0){
        vec3 axis=tangent.xyz-n*dot(n,tangent.xyz);
        if(dot(axis,axis)<1.e-9)axis=cross(n,abs(n.y)<.95?vec3(0,1,0):vec3(0,0,1));
        vec3 t=normalize(axis);
        vec3 tn=textureGrad(normalMap,uv,dx,dy).xyz*2.-1.;
        tn.xy*=uFactors.z;
        n=normalize(mat3(t,cross(n,t)*tangent.w,n)*tn);
    }
    vec2 mr=uFactors.xy;
    if((MATERIAL_MAPS&2)!=0) mr*=textureGrad(metalRoughMap,uv,dx,dy).bg;
    float metal=mr.x,rough=clamp(mr.y,.06,1.);
    float ao=1.;
    if((MATERIAL_MAPS&8)!=0) ao=mix(1.,textureGrad(aoMap,uv,dx,dy).r,uFactors.w);
    vec3 emit=uEmit;
#ifdef INDIRECT
    emit*=vTint;
#endif
    if((MATERIAL_MAPS&16)!=0) emit*=textureGrad(emissiveMap,uv,dx,dy).rgb;
    float fade=uFloor?smoothstep(3.,11.,length(world.xz-uFloorCenter.xz)):-1.;
    return Material(base,n,normalize(vertexNormal),emit,metal,rough,ao,fade,world);
}
