#include "draw_stream.glsl"
uniform vec2 uCenter;
uniform float uSpan;
uniform int uCount;
flat out int vBatch;
out vec2 vMap,vQuad;
flat out vec2 vSize;
void main(){
    const vec2 corners[6]=vec2[6](vec2(-1,-1),vec2(1,-1),vec2(1,1),
                                  vec2(1,1),vec2(-1,1),vec2(-1,-1));
    vBatch=gl_InstanceID-1;
    vQuad=corners[gl_VertexID];
    vec2 center=vec2(0);
    vSize=vec2(1);
    if(vBatch>=0&&vBatch<uCount){
        mat4 world=packets[vBatch].world;
        vec3 lo=packets[vBatch].low.xyz,hi=packets[vBatch].high.xyz;
        center=((world*vec4(.5*(lo+hi),1.)).xz-uCenter)/uSpan;
        vec3 extent=hi-lo;
        vec2 width=abs(world[0].xz)*extent.x+abs(world[1].xz)*extent.y+abs(world[2].xz)*extent.z;
        vSize=max(vec2(.0035),width/uSpan);
    }
    vMap=center+.5*vSize*vQuad;
    gl_Position=vec4(vMap*vec2(2,-2),0,1);
}
