#include "common.glsl"
#include "material.glsl"
#include "lighting.glsl"
layout(location=0) out vec4 result;
void main() {
    Material m=sampleMaterial();
    result=illuminate(m.world,m.base,m.normal,m.geometric,m.rough,m.metal,m.ao,m.emit,m.floorFade);
}
