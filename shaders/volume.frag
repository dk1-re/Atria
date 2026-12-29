#include "common.glsl"
#include "splits.glsl"
in vec2 uv; out vec4 result;
layout(binding=0) uniform sampler2D zmap;
layout(binding=8) uniform sampler2DShadow sunDepth;
uniform vec3 uSunColor,uSun;
uniform mat4 uSunVP;
uniform bool uShadows;
uniform float uFog;
void main(){
    vec3 ray=worldPosition(uv,texture(zmap,uv).r)-uEye;
    float path=min(length(ray),29.);
    vec3 dir=normalize(ray);
    const int steps=28;
    float ds=path/float(steps);
    vec3 march=dir*ds;
    vec3 world=uEye+noise(gl_FragCoord.xy)*march;
    vec3 q=(uSunVP*vec4(world,1.)).xyz*.5+.5;
    vec3 dq=(uSunVP*vec4(march,0.)).xyz*.5;
    float scatter=0.,transmittance=1.;
    float atten=exp(-.155*uFog*ds);
    for(int i=0;i<steps;i++){
        float lit=uShadows?texture(sunDepth,q):1.;
        if(uShadows&&uSunStyle>0){
            float z=-(uView*vec4(world,1.)).z;
            int layer=cascadeAt(z);
            if(layer<4){
                float a=sampleFogCascade(layer,world);
                float blend=fadeAt(layer,z);
                if(blend>0.&&layer<3)lit=sampleFogCascade(layer+1,world);
                lit=mix(a,lit,blend);
            }
        }
        world+=march;
        scatter+=transmittance*lit*(1.-atten);
        transmittance*=atten;
        q+=dq;
    }
    float anisotropy=.19+.79*pow(max(0.,dot(dir,uSun)),3.);
    vec3 haze=(1.-transmittance)*vec3(.105,.132,.184);
    result=vec4(haze+uSunColor*anisotropy*scatter,transmittance);
}
