#ifdef EDGE_MATERIAL
uniform mat4 uVP;
#endif
#include "material.glsl"
#include "packing.glsl"
layout(location=0) out vec4 albedoMetal;
layout(location=1) out vec4 normalRough;
layout(location=2) out vec4 emission;
layout(location=3) out vec4 geometry;
void main() {
    Material m=sampleMaterial();
    if(uPacked) {
        // Scale before sqrt encoding so instance tints > 1 do not clip.
        float gain=ceil(max(1.,max(m.base.r,max(m.base.g,m.base.b))));
        albedoMetal=vec4(sqrt(max(vec3(0.),m.base.rgb/gain)),m.metal);
        // Two 12-bit octahedral coordinates, each followed by half of roughness.
        uvec2 oct=uvec2(round(encodeNormal(m.normal)*4095.));
        uint rough=uint(round(m.rough*255.));
        uvec2 code=(oct<<4u)|uvec2(rough>>4u,rough&15u);
        normalRough=vec4(vec2(code)/65535.,0.,1.);
        emission=vec4(m.emit,1.);
        // 0..15 carry tint gain on meshes. 16..255 are floor fade values.
        // The built-in ground base <= .1 times tint <= 10 always has gain 1.
        float aux=m.floorFade<0.?gain-1.:16.+239.*m.floorFade;
        geometry=vec4(encodeNormal(m.geometric),aux/255.,m.ao);
    } else {
        albedoMetal=vec4(m.base.rgb,m.metal);
        normalRough=vec4(m.normal,m.rough);
        emission=vec4(m.emit,m.ao);
        geometry=vec4(m.geometric,m.floorFade);
    }
}
