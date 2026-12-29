#include "model.hpp"
#include "../vulkan/sculpture.hpp"
namespace atria {
void Model::addOrbit(bool knot){
    orbit::Mesh mesh;mesh.build();
    const size_t begin=knot?0:mesh.knotCount,end=knot?mesh.knotCount:mesh.points.size();
    const vec3 center=knot?vec3(0,1.83f,.18f):vec3(0);
    auto toVec=[](orbit::V p){return vec3(p.x,p.y,p.z);};
    // Group the static architecture by material. The sculpture spins as a
    // distinct mesh around its local centre, sharing one continuous surface.
    using Key=std::array<int,5>;
    std::map<Key,vector<size_t>> groups;
    for(size_t i=begin;i<end;i+=3){
        auto m=mesh.points[i].mat;
        if(knot)m={{.057f,.414f,.399f},.86f,0};
        auto q=[](float v){return int(v*1000+.5f);};
        groups[{q(m.base.x),q(m.base.y),q(m.base.z),q(m.metal),q(m.glow)}].push_back(i);
    }
    for(auto& [key,group]:groups){
        const auto first=indices.size();
        for(auto index:group)for(int j=0;j<3;++j){
            auto& p=mesh.points[index+j];vec3 n=toVec(p.normal);
            vec3 t=glm::normalize(glm::cross(n,std::abs(n.y)<.95f?vec3(0,1,0):vec3(1,0,0)));
            indices.push_back(Uint(verts.size()));
            verts.push_back({toVec(p.position)-center,n,vec4(t,1),vec2(0)});
        }
        Material m;
        vec3 color=vec3(key[0],key[1],key[2])*.001f;
        m.color=vec4(color,1);
        m.metal=key[3]*.001f;
        m.rough=knot?.23f:m.metal>.8f?.25f:m.metal>.35f?.3f:.5f;
        m.emit=color*(key[4]*.0043f);
        materials.push_back(m);finish(Uint(materials.size()-1),first);
    }
}
} // namespace atria
