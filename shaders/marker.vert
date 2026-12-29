#include "common.glsl"
#include "grid.glsl"
out vec3 tint;
out vec2 p;
flat out int light;
flat out int kind;
void main(){
    int i=gl_InstanceID;
    light=i;
    vec2 pos=vec2((gl_VertexID<<1)&2,gl_VertexID&2)*2.-1.;
    p=pos;
    kind=int(lights[i].view.w);
    bool fire=kind==2;
    vec2 size=fire?vec2(.22,.30):vec2(.044);
    vec4 clip=uVP*vec4(lights[i].sphere.xyz,1);
    clip.xy+=pos*size/uTanHalf;
    gl_Position=clip;
    tint=lights[i].energy.rgb;
}
