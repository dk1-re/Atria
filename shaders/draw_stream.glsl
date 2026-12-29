struct DrawPacket {
    mat4 world;
    vec4 normalX,normalY,normalZ,tint;
    vec4 low,high;
    uvec4 draw;
};
layout(std430,binding=3) readonly buffer Candidates {DrawPacket packets[];};
