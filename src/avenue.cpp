#include "model.hpp"
namespace atria {
// World-space avenue with a damp road, lane paint and recessed luminous rails.
// A tiny palette texture assigns colors without splitting the static mesh.
void Model::addAvenue(){
    constexpr int n=8;
    const auto palette=[](const std::array<vec3,n>& values){
        std::array<vec4,n> pixels;
        for(int i=0;i<n;++i)pixels[i]=vec4(values[i],1);
        auto tex=texture(GL_TEXTURE_2D,GL_RGBA16F,n,1);
        glTextureSubImage2D(tex,0,0,0,n,1,GL_RGBA,GL_FLOAT,pixels.data());
        glTextureParameteri(tex,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTextureParameteri(tex,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        return tex;
    };
    images.push_back(palette({vec3(.013f,.018f,.027f),vec3(.038f,.059f,.095f),vec3(.38f,.395f,.4f),
        vec3(.05f,.06f,.072f),vec3(.08f,.14f,.2f),vec3(.21f,.12f,.06f),vec3(.6f),vec3(.08f)}));
    images.push_back(palette({vec3(0),vec3(0),vec3(.12f,.10f,.07f),vec3(0),vec3(.13f,1.24f,2.5f),
        vec3(3.1f,.68f,.08f),vec3(2.65f,2.6f,2.24f),vec3(1.4f,.045f,.014f)}));
    Material m;m.base=images[0];m.emissive=images[1];m.emit=vec3(1);
    m.metal=.47f;m.rough=.26f;materials.push_back(m);
    auto block=[&](vec3 center,vec3 size,int slot,mat3 axes=mat3(1)){ 
        for(int axis=0;axis<3;axis++)for(int side:{-1,1}){
            vec3 normal(0),u(0),v(0);
            normal[axis]=float(side);u[(axis+1)%3]=1;v[(axis+2)%3]=float(side);
            Uint start=Uint(verts.size());
            for(auto p:{vec2(-1,-1),vec2(1,-1),vec2(1,1),vec2(-1,1)}){
                vec3 position=center+axes*(.5f*size*(normal+u*p.x+v*p.y));
                verts.push_back({position,axes*normal,vec4(axes*u,1),{(slot+.5f)/n,.5f}});
            }
            indices.insert(indices.end(),{start,start+1,start+2,start,start+2,start+3});
        }
    };
    block({0,-.045f,0},{90,.085f,90},0);
    block({0,.003f,0},{3.73f,.01f,80},1);
    for(int d:{-1,1}){
        block({d*1.82f,.052f,0},{.14f,.105f,75},3);
        block({d*1.65f,.011f,0},{.025f,.004f,75},2);
        block({d*.044f,.011f,0},{.024f,.004f,75},2);
        for(int i=-17;i<=17;++i){
            float z=2.12f*i;
            block({d*.82f,.012f,z},{.028f,.006f,.78f},2);
            block({d*1.73f,.052f,z},{.043f,.043f,1.84f},d>0?5:4);
            if(i%2==0){
                block({d*1.94f,.56f,z},{.044f,1.12f,.044f},3);
                block({d*1.81f,1.135f,z},{.34f,.029f,.07f},3);
                block({d*1.72f,1.112f,z},{.16f,.02f,.056f},6);
            }
        }
        for(int i=0;i<19;++i){
            float x=d*((i%3==1)?.39f:1.22f),z=33.f-i*3.6f+1.3f*d;
            if(i%7==1)continue;
            block({x,.083f,z},{.23f,.14f,.59f},3);
            block({x,.176f,z+.025f*d},{.207f,.065f,.30f},0);
            for(int l:{-1,1}){
                block({x+l*.079f,.101f,z+.301f*d},{.047f,.036f,.018f},7);
                block({x+l*.079f,.101f,z-.301f*d},{.055f,.036f,.018f},6);
            }
        }
    }
    // A pair of inclined pylons marks the vanishing point of the avenue.
    // All stays and lamps are actual geometry and cast the same sun shadows.
    auto beam=[&](vec3 a,vec3 b,float width,float depth,int slot) {
        vec3 up=glm::normalize(b-a);
        vec3 right=glm::normalize(glm::cross(up,vec3(0,0,1)));
        block((a+b)*.5f,vec3(width,glm::distance(a,b),depth),slot,
              mat3(right,up,glm::cross(right,up)));
    };
    constexpr float bridge=-16.8f;
    for(int side:{-1,1}){
        int light=side>0?5:4;
        vec3 bottom(side*1.98f,0,bridge),elbow(side*1.79f,2.85f,bridge);
        vec3 peak(side*.14f,10.9f,bridge);
        for(auto segment:{std::pair{bottom,elbow},std::pair{elbow,peak}}){
            auto a=segment.first,b=segment.second;
            beam(a,b,.225f,.42f,3);
            vec3 offset(0,0,.216f);
            beam(a+offset,b+offset,.068f,.018f,light);
        }
        for(int i=0;i<9;++i)for(int end:{-1,1}){
            vec3 anchor=glm::mix(elbow,peak,.46f+.053f*i);
            vec3 pier(1.8f*side,.14f,bridge+end*(2.65f+1.13f*i));
            beam(anchor,pier,.03f,.03f,i%4?2:light);
        }
        block(peak,{.19f,.16f,.21f},7);
    }
    block({0,10.61f,bridge},{.54f,.27f,.33f},3);
    block({0,4.26f,bridge},{3.15f,.22f,.45f},3);
    block({0,4.25f,bridge+.227f},{2.67f,.046f,.015f},6);
    finish(0,0);
}
}
