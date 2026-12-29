// At a 4x edge the centre may fall outside a covered triangle. At 1x,
// isolate thin primitives before a material error is amplified by TAA.
// Use the actual winning sample positions and immutable mesh data. Reuse
// the current VAO buffers; the layout is checked against Vertex at build time.
struct EdgeVertex { vec4 pnx; vec4 nyztxy; vec4 tzwuv; };
layout(std430,binding=6) readonly buffer EdgeVertices { EdgeVertex vertices[]; };
#ifdef TILED
layout(std430,binding=5) readonly buffer EdgeIndices { uint edgeIndices[]; };
#else
layout(std430,binding=4) readonly buffer EdgeIndices { uint edgeIndices[]; };
#endif
uniform vec2 uEdgeViewport,uSampleXY[4];
#ifdef INDIRECT
#include "draw_stream.glsl"
flat in uint vPacketID;
#else
uniform uint uInstanceBase;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform float uOrientation;
#endif

// Select 1x pixels with no same-primitive neighbours on at least one
// axis. Test the already resolved ownership, never interpolated inputs.
bool thinPrimitive(ivec2 p,uint id){
    ivec2 last=ivec2(uEdgeViewport)-1;
    bool left=p.x>0 && texelFetch(owner,p-ivec2(1,0),0).r==id;
    bool right=p.x<last.x && texelFetch(owner,p+ivec2(1,0),0).r==id;
    if(!left&&!right)return true;
    bool up=p.y<last.y && texelFetch(owner,p+ivec2(0,1),0).r==id;
    bool down=p.y>0 && texelFetch(owner,p-ivec2(0,1),0).r==id;
    return !up&&!down;
}

// For each vertex, form p = (clip.xy - ndc * clip.w) * size / 2.
// Cross products of the columns give the null vector of the 2x3 system.
// Normalizing it produces perspective-correct weights without dividing by
// each vertex w, which also handles triangles crossing the near plane.
void edgeMaterial(int mask,uint token,inout vec3 world,inout vec3 normal,inout vec4 tangent,
                  inout vec2 uv,inout vec2 dx,inout vec2 dy){
    vec2 samplePoint=vec2(.5);
    if(uOwnerSamples==4){
        samplePoint=vec2(0.);
        for(int i=0;i<4;++i)if((mask&(1<<i))!=0)samplePoint+=uSampleXY[i];
        samplePoint/=float(bitCount(mask));
    }
    vec2 ndc=(floor(gl_FragCoord.xy)+samplePoint)*2./uEdgeViewport-1.;
#ifdef INDIRECT
    DrawPacket record=packets[vPacketID];
    uint first=record.draw.y+3u*(token-record.draw.z);
    mat4 uModel=record.world;
    mat3 uNormalMatrix=mat3(record.normalX.xyz,record.normalY.xyz,record.normalZ.xyz);
    float uOrientation=record.normalX.w;
#else
    uint first=3u*(token-uInstanceBase);
#endif
    vec3 x,y,w;
    mat3 points,normals;
    mat3x4 tangents;
    mat3x2 tex;
    for(int i=0;i<3;++i){
        EdgeVertex v=vertices[edgeIndices[first+uint(i)]];
        vec4 point=uModel*vec4(v.pnx.xyz,1.);
        vec4 clip=uVP*point;
        vec2 p=(clip.xy-ndc*clip.w)*(.5*uEdgeViewport);
        x[i]=p.x;y[i]=p.y;w[i]=clip.w;
        points[i]=point.xyz;
        vec3 n=vec3(v.pnx.w,v.nyztxy.xy);
        vec4 t=vec4(v.nyztxy.zw,v.tzwuv.xy);
        if(uModel!=mat4(1.)){
            n=normalize(uNormalMatrix*n);
            t=vec4(normalize(mat3(uModel)*t.xyz),t.w*uOrientation);
        }
        normals[i]=n;tangents[i]=t;tex[i]=v.tzwuv.zw;
    }
    vec3 a=cross(x,y);
    float sum=dot(a,vec3(1.));
    if(abs(sum)<1.e-10||isnan(sum)||isinf(sum))return;
    vec3 bary=a/sum;
    // Differentiate the unnormalized areas before clamping tiny roundoff
    // outside a quantized raster edge. Mip gradients stay in pixel units.
    vec3 ax=cross(-w,y),ay=cross(x,-w);
    vec2 rawUV=tex*bary;
    dx=(tex*ax-rawUV*dot(ax,vec3(1.)))/sum;
    dy=(tex*ay-rawUV*dot(ay,vec3(1.)))/sum;
    bary=max(bary,vec3(0.));
    bary/=dot(bary,vec3(1.));
    world=points*bary;normal=normals*bary;tangent=tangents*bary;uv=tex*bary;
}
