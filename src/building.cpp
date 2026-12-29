#include "model.hpp"
namespace atria {
void Model::addBuilding(){
    // One shared, opaque mesh and two procedural maps. Thin mullions, dark
    // spandrels and lit rooms stay within the same draw and material.
    constexpr int w=512,h=256;
    vector<uint8_t> base(w*h*4),lit(w*h*4);
    std::mt19937 rng(41761);
    for(int j=0;j<16;j++)for(int i=0;i<32;i++){
        const int wing=i/8;
        unsigned r=rng()%100;
        bool on=(r>69||(j%7==2&&i%8>=2&&wing==2))&&j!=0;
        vec3 energy=r%4==0?vec3(.99f,.54f,.25f):vec3(.52f,.76f,.97f);
        energy*=.18f+(rng()%1000)/1300.f;
        for(int y=0;y<16;y++)for(int x=0;x<16;x++){
            int id=((j*16+y)*w+i*16+x)*4;
            bool pane=x>1&&x<15&&y>=3&&y<13&&x!=8;
            if(wing==1)pane=x>2&&x<13&&y>3&&y<11;
            if(wing==3)pane=x>1&&x<11&&y>1&&y<15;
            bool line=y==0||x==0;
            vec3 value=pane?vec3(.048f,.092f,.134f):line?vec3(.12f,.15f,.19f):vec3(.031f,.042f,.058f);
            auto glow=on&&pane?energy*(y==12?.47f:1.f):vec3(0);
            if(wing==1&&i%8==6&&x==1)glow=vec3(.4f,.6f,.77f);
            if(wing==2&&j%5==0&&y==0)glow=vec3(.13f,.26f,.41f);
            if(j==15&&y==14)glow=vec3(.5f,.65f,.78f);
            for(int c=0;c<3;++c){
                base[id+c]=uint8_t(255*value[c]);lit[id+c]=uint8_t(255*glow[c]);
            }
            base[id+3]=lit[id+3]=255;
        }
    }
    auto create=[&](const vector<uint8_t>& data){
        auto t=texture(GL_TEXTURE_2D,GL_RGBA8,w,h,10);
        glTextureSubImage2D(t,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
        glGenerateTextureMipmap(t);
        images.push_back(std::move(t));return images.back().id;
    };
    Material m;m.base=create(base);m.emissive=create(lit);m.emit=vec3(1.25f);
    m.rough=.34f;m.metal=.54f;materials.push_back(m);
    auto block=[&](float low,float high,float width,bool facade){
        const float r=width*.5f,t=r*.87f;
        const vec2 footprint[]={{r,t},{r,-t},{t,-r},{-t,-r},{-r,-t},{-r,t},{-t,r},{t,r}};
        auto point=[](vec2 xz,float y){return vec3(xz.x,y,xz.y);};
        for(int i=0;i<8;i++){
            vec2 a=footprint[i],b=footprint[(i+1)%8];
            vec3 tangent=glm::normalize(point(b-a,0.f));
            vec3 n=glm::cross(tangent,vec3(0,1,0));
            Uint k=Uint(verts.size());
            for(vec2 uv:{vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,1)}){
                auto pos=point(glm::mix(a,b,uv.x),glm::mix(low,high,uv.y));
                vec2 texcoord=facade&&i%2==0?vec2((i/2+uv.x)*.25f,uv.y):vec2(.001f);
                verts.push_back({pos,n,vec4(tangent,1),texcoord});
            }
            indices.insert(indices.end(),{k,k+1,k+2,k,k+2,k+3});
        }
        for(int top:{0,1}){
            Uint k=Uint(verts.size());
            for(auto p:footprint)verts.push_back({point(p,top?high:low),{0,top?1.f:-1.f,0},{1,0,0,1},{.015f,.024f}});
            for(Uint i=1;i<7;++i){
                indices.push_back(k);indices.push_back(k+i+(top?0:1));indices.push_back(k+i+(top?1:0));
            }
        }
    };
    block(0,.96f,1.f,true);block(.96f,.977f,1.035f,false);block(.977f,1,.78f,false);
    finish(0,0);
}
}
