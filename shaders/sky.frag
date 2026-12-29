#include "common.glsl"
in vec2 uv; out vec4 result;
layout(binding=5) uniform samplerCube environmentMap;
uniform int uSky;
uniform vec3 uSun,uHorizon,uZenith,uSunDisc;
uniform float uIBL,uMix;
void main(){
    vec3 d=normalize(worldPosition(uv,1.)-uEye);
    vec3 background=textureLod(environmentMap,d,0.).rgb*uIBL;
    if(uSky==1) {
        background=mix(uHorizon,uZenith,smoothstep(-.25,1.,d.y));
        background+=textureLod(environmentMap,d,1.).rgb*uMix;
        background+=pow(max(dot(d,uSun),0.),42.)*uSunDisc;
    } else if(uSky==2) {
        background=mix(uHorizon,uZenith,smoothstep(.0,.38,d.y));
    }
    result=vec4(background,1.);
}
