// Four overlapping ranges, indexed using positive (linear) camera depth.
layout(binding=13) uniform sampler2DArrayShadow cascadeMap;
uniform mat4 uCascade[4];
uniform vec4 uEnd,uFadeAt;
uniform int uSunStyle;
int cascadeAt(float depth){
    return int(depth>uEnd.x)+int(depth>uEnd.y)+int(depth>uEnd.z)+int(depth>uEnd.w);
}
float fadeAt(int i,float z){
    return smoothstep(uFadeAt[i],uEnd[i],z);
}
float sampleFogCascade(int i,vec3 world){
    vec3 q=(uCascade[i]*vec4(world,1.)).xyz*.5+.5;
    return texture(cascadeMap,vec4(q.xy,float(i),q.z));
}
