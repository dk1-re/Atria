layout(binding=0) uniform sampler2D baseMap;
#ifdef OWNER_PASS
layout(location=0) out uint owner;
#ifdef INDIRECT
flat in uint vFirstTriangle;
#define uFirstTriangle vFirstTriangle
#else
uniform uint uFirstTriangle;
#endif
#endif
uniform float uCutoff,uBaseAlpha;
uniform bool uHasBase;
in vec2 vUV;
#ifdef RADIAL
in vec3 vWorld;
uniform vec4 uSource;
#endif
void main() {
    vec2 dx=dFdxFine(vUV),dy=dFdyFine(vUV);
    if(uCutoff>=0.&&uBaseAlpha*(uHasBase?textureGrad(baseMap,vUV,dx,dy).a:1.)<uCutoff)discard;
#ifdef OWNER_PASS
    owner=uFirstTriangle+uint(gl_PrimitiveID);
#endif
#ifdef RADIAL
    gl_FragDepth=length(vWorld-uSource.xyz)/uSource.w;
#endif
}
