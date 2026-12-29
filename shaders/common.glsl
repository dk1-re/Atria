const float PI=3.14159265359;
uniform mat4 uView,uVP,uInvVP;
uniform vec3 uEye;
uniform vec2 uViewport,uClip,uTanHalf,uJitter;
float sat(float x){ return clamp(x,0.,1.); }
float linearZ(float depth) {return uClip.x*uClip.y/(uClip.y-depth*(uClip.y-uClip.x));}
vec3 viewPosition(vec2 uv,float z) { return vec3(((uv-uJitter)*2.-1.)*uTanHalf*z,-z); }
vec3 worldPosition(vec2 uv,float depth) {
    vec4 world=uInvVP*vec4(uv*2.-1.,depth*2.-1.,1.);
    return world.xyz/world.w;
}
float noise(vec2 p){return fract(52.98206*fract(dot(p,vec2(.06711056,.00583715))));}
