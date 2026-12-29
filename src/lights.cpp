#include "scene.hpp"
namespace atria {
mat4 Instance::transform(float seconds) const {
    // Column vectors. Scale, local X/Y/Z rotation (degrees), then world translation.
    vec3 angles=glm::radians(rotation+spin*seconds);
    // "travel" is the vector from one endpoint to the other. Zero speed
    // at both ends makes the motion continuous when the path reverses.
    vec3 offset=position;
    if(period>0) {
        float t=glm::two_pi<float>()*(seconds/period+phase);
        offset+=travel*(.5f-.5f*std::cos(t));
    }
    mat4 m=glm::translate(mat4(1),offset);
    m=glm::rotate(m,angles.z,vec3(0,0,1));
    m=glm::rotate(m,angles.y,vec3(0,1,0));
    m=glm::rotate(m,angles.x,vec3(1,0,0));
    return glm::scale(m,scale);
}

// Authored lights always occupy a stable prefix. A deterministic optional fill
// preserves the first N lights when stress tests change only the requested count.
vector<Light> makeLights(const Settings& s) {
    require(s.lights>=0 && s.lights<=s.lightLimit(),"Too many lights for this scene");
    vector<Light> result; result.reserve(s.lights);
    int used=0;
    const mat4 view=s.camera.view();
    const auto& gen=s.generator;
    auto random=[&](Uint i) {
        i+=gen.seed;
        i^=i>>16; i*=0x7feb352du; i^=i>>15; i*=0x846ca68bu; i^=i>>16;
        return float(i>>8)*(1.f/16777216.f);
    };
    for(int k=0;k<s.lights;++k) {
        vec3 p,rgb; float radius=0,shadow=-1;
        Marker marker=Marker::Dot;
        if(size_t(k)<s.pointLights.size()) {
            const PointLamp& light=s.pointLights[k];
            p=light.position;radius=light.radius;marker=light.marker;
            rgb=light.color*light.intensity;
            if(light.flicker)
                rgb*=.93f+.05f*std::sin(12.5f*s.time+float(k)*18)+.02f*std::sin(28.f*s.time+k);
            if(light.castsShadow&&used<s.shadowBudget)shadow=float(used++);
        } else {
            float a=random(k*13+31), b=random(k*13+32), c=random(k*13+33), d=random(k*13+34);
            if(gen.style==Fill::Swarm) {
                float t=s.time*(.35f+.45f*a)+70.f*b;
                p={a*21.f-10.8f+.46f*std::sin(t),.52f+5.8f*c*c+.28f*std::sin(1.5f*t),
                   3.85f*(b-.5f)+.43f*std::cos(t*.7f)};
                if(k%3==1) p.z+=(k%2?3.7f:-3.7f);
                radius=1.15f+1.95f*d;
                vec3 amber(1,.43f,.085f), blue(.054f,.56f,1.f), rose(1,.1f,.07f);
                rgb=(d<.32f?blue:(d<.39f?rose:amber))*(.22f+1.65f*b*b)*(.91f+.09f*std::sin(t*2));
            } else {
                float angle=a*glm::two_pi<float>()+.26f*s.time;
                p=vec3(3.f*std::cos(angle),.6f+2.9f*b,3.f*std::sin(angle));
                radius=5.f;
                rgb=(k%2?vec3(1,.43f,.15f):vec3(.3f,.68f,1))*(k<3?3.f:.14f);
            }
            rgb*=gen.power;p+=gen.offset;
        }
        result.push_back({vec4(p,radius),vec4(rgb*s.lightGain,shadow),
                          vec4(vec3(view*vec4(p,1)),float(int(marker)))});
    }
    return result;
}
} // namespace atria
