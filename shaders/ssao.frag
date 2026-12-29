#include "common.glsl"
layout(binding=0) uniform sampler2D zmap;
in vec2 uv;
out vec2 result;
uniform float uRadius;
// Snap UV and depth to the same pixel. Mixing a fractional ray with nearest
// depth produced artificial stripes on nearly horizontal studio surfaces.
vec3 at(vec2 p) {
    ivec2 pixel=clamp(ivec2(p*uViewport),ivec2(0),ivec2(uViewport)-1);
    return viewPosition((vec2(pixel)+.5)/uViewport,linearZ(texelFetch(zmap,pixel,0).r));
}
vec3 closer(vec3 a,vec3 b){return abs(a.z)<abs(b.z)?a:b;}
void main(){
    vec2 center=(floor(uv*uViewport)+.5)/uViewport;
    vec3 p=at(center);
    float z=-p.z;
    if(z>=uClip.y-.01){result=vec2(1.,z);return;}
    vec2 texel=1./uViewport;
    vec3 dx=closer(at(center+vec2(texel.x,0))-p,p-at(center-vec2(texel.x,0)));
    vec3 dy=closer(at(center+vec2(0,texel.y))-p,p-at(center-vec2(0,texel.y)));
    vec3 n=normalize(cross(dx,dy));
    float phase=noise(gl_FragCoord.xy)*PI*2.;
    float sum=0.;
    const int taps=16;
    for(int i=0;i<taps;++i) {
        float a=phase+float(i)*2.399963;
        float r=(float(i)+.6)/float(taps);
        vec2 tap=center+vec2(cos(a),sin(a))*uRadius*r/(2.*z*uTanHalf);
        vec3 v=at(tap)-p;
        float d2=max(dot(v,v),.00001);
        float horizon=max(dot(n,v)*inversesqrt(d2)-.11,0.);
        sum+=horizon*max(1.-d2/(uRadius*uRadius),0.);
    }
    result=vec2(exp(-sum*4.25/float(taps)),z);
}
