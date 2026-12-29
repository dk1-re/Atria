#include "common.glsl"
in vec2 uv;
layout(binding=0) uniform sampler2D frame;
layout(binding=1) uniform sampler2D bloom;
layout(binding=2) uniform sampler2D volume;
layout(binding=3) uniform sampler2D temporalInfo;
uniform float uSharpen;
uniform int uInspect,uRayView;
out vec4 result;
uniform float uBloom,uExposure,uFog;
uniform int uMode;
uniform bool uFXAA;
vec3 tonemap(vec3 x) {
    return clamp((x*(2.51*x+.03))/(x*(2.43*x+.59)+.14),0.,1.);
}
float luminance(vec3 c){return dot(c,vec3(.2126,.7152,.0722));}
vec3 edgeFilter(vec2 p) {
    vec2 dx=vec2(1./uViewport.x,0.),dy=vec2(0.,1./uViewport.y);
    vec3 center=texture(frame,p).rgb;
    vec3 n=texture(frame,p+dy).rgb,s=texture(frame,p-dy).rgb;
    vec3 e=texture(frame,p+dx).rgb,w=texture(frame,p-dx).rgb;
    float a=luminance(n),b=luminance(s),c=luminance(e),d=luminance(w);
    float hi=max(max(a,b),max(c,d)),lo=min(min(a,b),min(c,d));
    if(hi-lo<max(.03,.18*hi))return center;
    vec2 dir=vec2(a-b,d-c);
    dir/=max(max(abs(dir.x),abs(dir.y)),.0001);
    vec2 stepUV=.63*dir/uViewport;
    vec3 side=.5*(texture(frame,p-stepUV).rgb+texture(frame,p+stepUV).rgb);
    return mix(center,side,.52);
}
void main() {
    if(uRayView>0){
        vec4 m=texelFetch(temporalInfo,ivec2(gl_FragCoord.xy),0);
        vec3 c=vec3(uRayView==1?m.r:m.g);
        if(uRayView==3)c=mix(vec3(.15,.06,.125),vec3(.21,.94,.76),m.b);
        if(uRayView==4)c=mix(vec3(.91,.29,.09),vec3(.21,.55,.92),m.a);
        result=vec4(m.a>0.?c:vec3(.027,.037,.062),1.);return;
    }
    if(uInspect>=3){
        vec3 layer=texelFetch(temporalInfo,ivec2(gl_FragCoord.xy),0).rgb;
        result=vec4(layer,1.);return;
    }
    if(uInspect==1||uInspect==2){
        vec4 t=texelFetch(temporalInfo,ivec2(gl_FragCoord.xy),0);
        vec2 dir=t.xy*2.-1.;
        float speed=sat(length(dir));
        vec3 velocity=mix(vec3(.04,.06,.09),vec3(.5+.5*dir.x,.54+.46*dir.y,1.-.53*(dir.x+dir.y)),speed);
        vec3 history=t.a<.5?vec3(1.,.24,.13):mix(vec3(.09,.10,.18),vec3(.23,.94,.80),t.z);
        result=vec4(uInspect==1?velocity:history,1.);return;
    }
    vec3 c=texture(frame,uv).rgb;
    if(uMode==0 || uMode==7) {
        if(uFXAA) c=edgeFilter(uv);
        if(uSharpen>0.){
            vec3 n=textureOffset(frame,uv,ivec2(0,1)).rgb;
            vec3 s=textureOffset(frame,uv,ivec2(0,-1)).rgb;
            vec3 e=textureOffset(frame,uv,ivec2(1,0)).rgb;
            vec3 w=textureOffset(frame,uv,ivec2(-1,0)).rgb;
            vec3 high=c-.25*(n+s+e+w);
            vec3 radius=.18*c+.001;
            c+=clamp(uSharpen*high,-radius,radius);
        }
        if(uFog>0. && uMode==0){
            vec4 fog=texture(volume,uv);
            c=c*fog.a+fog.rgb;
        }
        if(uBloom>0.) c+=texture(bloom,uv).rgb*uBloom;
        vec2 pos=uv*2.-1.;
        c*=1.-.16*smoothstep(.15,1.78,dot(pos,pos));
        c=tonemap(max(c*exp2(uExposure),0.));
    }
    c=mix(c*12.92,1.055*pow(max(c,0.),vec3(1./2.4))-.055,step(vec3(.0031308),c));
    result=vec4(c+(noise(gl_FragCoord.xy)-.5)/255.,1);
}
