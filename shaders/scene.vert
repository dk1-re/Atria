layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 tangent;
layout(location=3) in vec2 uv;
uniform mat4 uVP;
#ifdef INDIRECT
#include "draw_stream.glsl"
layout(location=4) in uint packetID;
flat out uint vFirstTriangle;
#ifdef EDGE_MATERIAL
flat out uint vPacketID;
#endif
flat out vec3 vTint,vFloorCenter;
#else
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform float uOrientation;
#endif
out vec3 vWorld;
out vec3 vNormal;
out vec4 vTangent;
out vec2 vUV;
invariant gl_Position;
void main() {
#ifdef INDIRECT
    mat4 uModel=packets[packetID].world;
    mat3 uNormalMatrix=mat3(packets[packetID].normalX.xyz,packets[packetID].normalY.xyz,packets[packetID].normalZ.xyz);
    float uOrientation=packets[packetID].normalX.w;
    vFirstTriangle=packets[packetID].draw.z;
#ifdef EDGE_MATERIAL
    vPacketID=packetID;
#endif
    vTint=packets[packetID].tint.xyz;
    vFloorCenter=uModel[3].xyz;
#endif
    vec4 world=uModel*vec4(position,1.);
    vWorld=world.xyz;
    // Mesh-local frames have already been normalized during import.
    // Leave them unchanged for identity instances.
    if(uModel==mat4(1.)) {
        vNormal=normal;
        vTangent=tangent;
    } else {
        vNormal=normalize(uNormalMatrix*normal);
        vTangent=vec4(normalize(mat3(uModel)*tangent.xyz),tangent.w*uOrientation);
    }
    vUV=uv;
    gl_Position=uVP*world;
}
