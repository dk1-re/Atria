struct RayBox { vec4 lo,hi; };
struct Obj { mat4 toLocal;uvec4 range; };
struct Triangle { vec4 p,u,v; };
struct Cutout { vec4 uv01,uv2LayerCutoff; };
layout(std430,binding=0) readonly buffer World { RayBox tlas[]; };
layout(std430,binding=1) readonly buffer Meshes { RayBox blas[]; };
layout(std430,binding=2) readonly buffer Geometry { Triangle faces[]; };
layout(std430,binding=3) readonly buffer Placements { Obj objects[]; };
layout(std430,binding=4) readonly buffer Masked { Cutout masks[]; };
layout(binding=2) uniform sampler2DArray opacity;
uniform int uTopCount;

vec3 inverseDir(vec3 d){
    vec3 safe=mix(vec3(-1.e-20),vec3(1.e-20),greaterThanEqual(d,vec3(0.)));
    return 1./mix(d,safe,lessThan(abs(d),vec3(1.e-20)));
}
bool crosses(RayBox node,vec3 origin,vec3 inv,float limit){
    vec3 a=(node.lo.xyz-origin)*inv,b=(node.hi.xyz-origin)*inv;
    vec3 v=min(a,b),w=max(a,b);
    float entry=max(max(v.x,v.y),max(0.,v.z));
    float exitAt=min(min(w.x,w.y),min(limit,w.z));
    return entry<=exitAt;
}
bool triangleHit(Triangle tri,vec3 origin,vec3 direction,float limit,out vec3 hitPoint){
    // Two-sided Moller-Trumbore with object-space directions intentionally
    // unnormalised. The ray parameter remains in world metres under scaling.
    vec3 p=cross(direction,tri.v.xyz);
    float det=dot(tri.u.xyz,p);
#ifdef REFERENCE_BVH
    if(abs(det)<1.e-10)return false;
    vec3 from=origin-tri.p.xyz;
    float u=dot(from,p)/det;
    if(u<0.||u>1.)return false;
    vec3 q=cross(from,tri.u.xyz);
    float v=dot(direction,q)/det;
    if(v<0.||u+v>1.)return false;
    float hit=dot(tri.v.xyz,q)/det;
    if(hit<=.00005||hit>=limit)return false;
#else
    // Test the complete barycentric interval together. One inverse per
    // triangle and only a surviving hit reaches the opacity texture.
    float reciprocal=1./(abs(det)<1.e-10?1.:det);
    vec3 from=origin-tri.p.xyz;
    vec3 q=cross(from,tri.u.xyz);
    float u=dot(from,p)*reciprocal;
    float v=dot(direction,q)*reciprocal;
    float hit=dot(tri.v.xyz,q)*reciprocal;
    if(!(abs(det)>=1.e-10&&u>=0.&&v>=0.&&u+v<=1.&&hit>.00005&&hit<limit))return false;
#endif
    hitPoint=vec3(u,v,hit);
    if(tri.u.w>=0.){
        Cutout m=masks[int(tri.u.w)];
        vec2 uv=m.uv01.xy*(1.-u-v)+m.uv01.zw*u+m.uv2LayerCutoff.xy*v;
        return textureLod(opacity,vec3(uv,m.uv2LayerCutoff.z),0.).r>=m.uv2LayerCutoff.w;
    }
    return true;
}
bool occluded(vec3 world,vec3 dir,float limit,uint owner){
    vec3 inv=inverseDir(dir);
    int top=0;
    while(top<uTopCount){
        int index=0;
#ifndef REFERENCE_BVH
        // For one placement the BLAS root already encloses the entire mesh.
        if(uTopCount==1)top=1;
        else
#endif
        {
            RayBox outer=tlas[top];
            bool leaf=outer.lo.w>=0.;
            bool touched=crosses(outer,world,inv,limit);
            top=(!touched&&!leaf)?int(outer.hi.w):top+1;
            if(!leaf||!touched)continue;
            index=int(outer.lo.w);
        }
        Obj obj=objects[index];
        if((obj.range.w&0x80000000u)!=0u)continue;
        vec3 o=(obj.toLocal*vec4(world,1.)).xyz;
        vec3 d=mat3(obj.toLocal)*dir;
        vec3 localInverse=inverseDir(d);
        uint j=obj.range.x;
        while(j<obj.range.y){
            RayBox box=blas[j];
            bool inside=crosses(box,o,localInverse,limit);
            bool endNode=box.lo.w>=0.;
            j=(!inside&&!endNode)?uint(box.hi.w):j+1u;
            if(!inside||!endNode)continue;
            for(int k=0;k<int(box.hi.w);++k){
                Triangle t=faces[int(box.lo.w)+k];
                vec3 ignored;
                if(obj.range.z+uint(t.p.w)!=owner&&triangleHit(t,o,d,limit,ignored))return true;
            }
        }
    }
    return false;
}
