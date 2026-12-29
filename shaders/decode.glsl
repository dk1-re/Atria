#include "packing.glsl"
// Share the exact packed and full-precision decoding with post-lighting passes.
void decodeSurface(vec4 a,vec4 b,vec4 c,vec4 d,out vec3 base,out vec3 n,out vec3 geo,
                   out float rough,out float ao,out float fade){
    if(uPacked) {
        uvec2 code=uvec2(round(b.xy*65535.));
        float aux=round(d.z*255.);
        float gain=aux<16.?1.+aux:1.;
        base=a.rgb*a.rgb*gain;
        n=decodeNormal(vec2(code>>4u)/4095.);
        geo=decodeNormal(d.xy);
        rough=clamp(float(((code.x&15u)<<4u)|(code.y&15u))/255.,.06,1.);
        ao=d.a;
        fade=aux<16.?-1.:(aux-16.)/239.;
    } else {
        base=a.rgb;
        n=normalize(b.xyz);
        geo=normalize(d.xyz);
        rough=clamp(b.a,.06,1.);
        ao=c.a;fade=d.a;
    }
}
