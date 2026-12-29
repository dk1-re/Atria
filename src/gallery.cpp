#include "model.hpp"
namespace atria {
// A small studio built from actual opaque geometry. Off-axis softboxes also
// provide a controlled test for objects visible in local probes but not on screen.
void Model::addGallery(){
    auto material=[&](vec3 color,float metal,float rough,vec3 emit=vec3(0)){
        Material m;m.color=vec4(color,1);m.metal=metal;m.rough=rough;m.emit=emit;
        materials.push_back(m);
        return Uint(materials.size()-1);
    };
    const auto back=material({.009f,.015f,.032f},.14f,.8f);
    const auto panel=material({.026f,.044f,.078f},.42f,.42f);
    const auto rail=material({.062f,.092f,.128f},.71f,.33f);
    const auto trim=material({.36f,.21f,.095f},.82f,.28f);
    const auto warm=material({.7f,.45f,.28f},0,.37f,{4.6f,1.4f,.32f});
    const auto cool=material({.2f,.38f,.64f},0,.37f,{.25f,1.76f,4.3f});
    const auto fill=material({.7f,.75f,.81f},0,.33f,{4.2f,4.1f,3.9f});
    struct Block { vec3 center,halfSize; Uint mat; };
    vector<Block> blocks;
    auto box=[&](vec3 c,vec3 size,Uint mat){blocks.push_back({c,size*.5f,mat});};
    box({-2.85f,3,0},{.15f,6.15f,20},back);
    for(int i=-8;i<=8;i++){
        const float z=i*1.12f;
        box({-2.72f,2.2f,z},{.14f,4.25f,1.09f},panel);
        box({-2.62f,.13f,z},{.14f,.21f,1.106f},rail);
        if(std::abs(i)<3)continue;
        for(int j=-4;j<=4;++j)
            box({-2.602f,2.18f,z+j*.12f},{.105f,3.98f,.055f},rail);
    }
    for(int side:{-1,1}){
        float z=side*3.42f;
        const Uint strip=side==1?warm:cool;
        box({-2.49f,2.25f,z},{.24f,4.5f,.42f},back);
        box({-2.34f,2.25f,z},{.09f,4.32f,.26f},rail);
        box({-2.29f,2.25f,z},{.035f,3.9f,.061f},strip);
        box({-2.29f,2.25f,z+.113f*side},{.033f,4.22f,.016f},trim);
        box({-2.39f,.278f,z+1.76f*side},{.11f,.026f,3.12f},strip);
        // Softboxes are behind the camera or beyond the sides of the set.
        box({4.22f,2.27f,4.45f*side},{2.3f,3.28f,.06f},fill);
        box({5.72f,2.31f,4.47f*side},{.36f,3.51f,.085f},strip);
        box({7.55f,1.9f,side*2.6f},{.08f,3.35f,1.33f},fill);
    }
    box({-2.514f,.278f,0},{.11f,.026f,6.37f},trim);
    box({2.2f,5.4f,0},{4.1f,.09f,2.75f},fill);
    for(Uint m=0;m<materials.size();++m){
        size_t start=indices.size();
        for(const auto& b:blocks)if(b.mat==m)for(int axis=0;axis<3;axis++)for(int side:{-1,1}){
            vec3 n(0),u(0),v(0);
            n[axis]=float(side);u[(axis+1)%3]=1;v[(axis+2)%3]=float(side);
            Uint first=Uint(verts.size());
            for(vec2 t:{vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,1)}){
                vec3 corner=n+u*(2*t.x-1)+v*(2*t.y-1);
                verts.push_back({b.center+corner*b.halfSize,n,vec4(u,1),t});
            }
            indices.insert(indices.end(),{first,first+1,first+2,first,first+2,first+3});
        }
        if(indices.size()>start)finish(m,start);
    }
}
}
