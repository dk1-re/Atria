#include "common.glsl"
#include "packing.glsl"
layout(binding=0) uniform sampler2D depthMap;
layout(binding=1) uniform sampler2D geoMap;
uniform int uStride;
uniform vec3 uSun;
ivec2 sourcePixel(ivec2 low){
    return min(low*uStride+uStride/2,ivec2(uViewport)-1);
}
vec2 toGrid(vec2 uv){
    return (uv*uViewport-(float(uStride/2)+.5))/float(uStride);
}
vec3 geometryAt(ivec2 p){
    vec4 g=texelFetch(geoMap,p,0);
    return uPacked?decodeNormal(g.xy):normalize(g.xyz);
}
