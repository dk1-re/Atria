#include "common.glsl"
layout(binding=0) uniform sampler2D depthRange;
uniform vec3 uSun;
uniform float uDistance;
uniform int uLastLevel;
// R is occlusion. G records the originating surface's linear view depth for
// rejection at MSAA edges and when shading transparent foreground geometry.
layout(location=0) out vec2 result;
vec3 point(ivec2 p){
    p=clamp(p,ivec2(0),ivec2(uViewport)-1);
    float d=texelFetch(depthRange,p,0).r;
    return viewPosition((vec2(p)+.5)/uViewport,linearZ(d));
}
vec3 smoothSide(vec3 a,vec3 b){return abs(a.z)<abs(b.z)?a:b;}
vec2 screen(vec3 q){return .5+.5*q.xy/(-q.z*uTanHalf)+uJitter;}
void main(){
    ivec2 p=ivec2(gl_FragCoord.xy);
    vec3 at=point(p);
    float z=-at.z;
    result=vec2(0.,z);
    if(z>min(uClip.y-.01,36.)||uDistance<=0.)return;
    vec3 dx=smoothSide(point(p+ivec2(1,0))-at,at-point(p-ivec2(1,0)));
    vec3 dy=smoothSide(point(p+ivec2(0,1))-at,at-point(p-ivec2(0,1)));
    vec3 n=cross(dx,dy);
    if(dot(n,n)<1.e-16)return;
    n=normalize(n);
    vec3 sun=mat3(uView)*uSun;
    float nl=dot(n,sun);
    if(nl<=.035)return;
    float pixel=2.*z*uTanHalf.y/uViewport.y;
    vec3 source=at+n*(.002+.48*pixel);
    float limit=sun.z>0.?min(uDistance,(-source.z-uClip.x)/sun.z):uDistance;
    if(limit<=0.)return;
    vec3 end=source+sun*limit;
    vec2 start=screen(source),delta=screen(end)-start;
    float len=length(delta*uViewport);
    if(len<1.25)return;
    float phase=noise(gl_FragCoord.xy);
    float count=min(20.,ceil(len));
    int coarse=clamp(int(floor(log2(max(1.,len/count)))),0,min(3,uLastLevel));
    for(int i=0;i<int(count);i++){
        float f=(float(i)+.65+.35*phase)/count;
        if(f*len<1.3)continue;
        vec2 uv=start+delta*f;
        if(any(lessThanEqual(uv,vec2(0.)))||any(greaterThanEqual(uv,vec2(1.))))break;
        float ray=-1./mix(1./source.z,1./end.z,f);
        float bias=.002+.21*pixel;
        float thickness=min(.12,.032+pixel*1.4);
        if(coarse>0){
            vec2 span=textureLod(depthRange,uv,float(coarse)).rg;
            if(ray<=linearZ(span.x)+bias||ray>=linearZ(span.y)+thickness)continue;
        }
        ivec2 hit=min(ivec2(uv*uViewport),ivec2(uViewport)-1);
        vec3 obstacle=point(hit);
        float gap=ray+obstacle.z;
        // Require separation from the receiver plane to suppress self-shadow.
        if(gap<=bias||gap>=thickness||dot(obstacle-at,n)<.001+.28*pixel)continue;
        float edge=min(min(uv.x,uv.y),min(1.-uv.x,1.-uv.y));
        result.x=.86*smoothstep(0.,.065,edge)*(1.-smoothstep(.55,1.,f))*
                 (1.-smoothstep(.63*thickness,thickness,gap))*smoothstep(.035,.18,nl);
        break;
    }
}
