#pragma once
// Original procedural exhibition for the Vulkan subpass comparison. All math
// and vertices are deterministic. No asset loaders, network or GLM required.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
namespace orbit {
constexpr float pi=3.14159265358979323846f;
struct V { float x,y,z; };
inline V operator+(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline V operator-(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline V operator*(V a,float f){return {a.x*f,a.y*f,a.z*f};}
inline float dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline V unit(V a){return a*(1.f/std::sqrt(std::max(1.e-15f,dot(a,a))));}
inline V mix(V a,V b,float t){return a+(b-a)*t;}
struct Material{V base;float metal=0,glow=0;};
struct Point{V position,normal;Material mat;};
struct Mesh{
    std::vector<Point> points;
    size_t knotCount=0;
    void triangle(Point a,Point b,Point c){
        if(dot(cross(b.position-a.position,c.position-a.position),a.normal+b.normal+c.normal)<0)std::swap(b,c);
        points.insert(points.end(),{a,b,c});
    }
    void patch(Point a,Point b,Point c,Point d){
        triangle(a,b,c);triangle(a,c,d);
    }
    template<class F>void grid(int u,int v,F f){
        for(int i=0;i<u;++i)for(int j=0;j<v;++j){
            float x=float(i)/u,y=float(j)/v,xx=float(i+1)/u,yy=float(j+1)/v;
            patch(f(x,y),f(xx,y),f(xx,yy),f(x,yy));
        }
    }
    void solid(V low,V high,Material mat){
        const V x={high.x-low.x,0,0},y={0,high.y-low.y,0},z={0,0,high.z-low.z};
        auto side=[&](V o,V a,V b,V n){
            patch({o,n,mat},{o+a,n,mat},{o+a+b,n,mat},{o+b,n,mat});
        };
        side(low,x,y,{0,0,-1});side(low+z,x,y,{0,0,1});
        side(low,x,z,{0,-1,0});side(low+y,x,z,{0,1,0});
        side(low,z,y,{-1,0,0});side(low+x,z,y,{1,0,0});
    }
    void ball(V o,float radius,Material mat){
        grid(48,25,[&](float u,float v){
            float a=2*pi*u,b=pi*(v-.5f);
            V n{std::cos(a)*std::cos(b),std::sin(b),std::sin(a)*std::cos(b)};
            auto m=mat;m.base=m.base*(.79f+.21f*n.y);
            return Point{o+n*radius,n,m};
        });
    }
    void drum(V base,float radius,float height,Material side,Material lid){
        constexpr int sides=88;
        V up{0,1,0},high=base+up*height;
        for(int i=0;i<sides;++i){
            float a=i*(2*pi/sides),b=(i+1)*(2*pi/sides);
            V n={std::cos(a),0,std::sin(a)},m={std::cos(b),0,std::sin(b)};
            V p=n*radius,q=m*radius;
            patch({base+p,n,side},{base+q,m,side},{high+q,m,side},{high+p,n,side});
            triangle({high,up,lid},{high+q,up,lid},{high+p,up,lid});
        }
    }
    static V knot(float t){
        return {.425f*(std::sin(t)+2*std::sin(2*t)),1.83f+.41f*(std::cos(t)-2*std::cos(2*t)),
                -.45f*std::sin(3*t)+.18f};
    }
    void build(){
        points.clear();points.reserve(150000);
        const Material slate{{.033f,.052f,.078f},.7f},gold{{.68f,.295f,.073f},.95f},
            porcelain{{.48f,.52f,.55f},.13f},teal{{.01f,.32f,.38f},.92f},
            copper{{.42f,.122f,.046f},.79f},lamp{{1,.52f,.175f},0,1},ice{{.11f,.58f,1},0,.82f};
        grid(256,24,[&](float u,float v){
            float t=u*2*pi,a=v*2*pi;
            V c=knot(t),d=unit(knot(t+.001f)-knot(t-.001f));
            V x=unit(cross(d,{0,0,1})),y=unit(cross(d,x));
            V n=x*std::cos(a)+y*std::sin(a);
            float f=std::clamp(.5f+.73f*std::cos(t*3+.6f),0.f,1.f);
            V tint=mix({.012f,.25f,.29f},{.48f,.81f,.7f},f);
            tint=tint*(.83f+.17f*std::sin(t*6));
            return Point{c+n*.192f,n,{tint,.97f}};
        });
        knotCount=points.size();
        for(int i=0;i<3;++i){
            grid(124,8,[&](float u,float v){
                float a=pi*(1.12f*u-.06f),b=2*pi*v;
                V n{std::cos(a),std::sin(a),0};
                V tangent=n*std::cos(b)+V{0,0,1}*std::sin(b);
                V c=V{-.15f,.62f,-1.04f}+n*(2.17f+.093f*i);
                return Point{c+tangent*(i==1?.014f:.031f),tangent,i==1?lamp:gold};
            });
        }
        drum({0,.001f,0},1.64f,.133f,slate,slate);
        drum({0,.134f,0},1.59f,.026f,lamp,gold);
        drum({0,.16f,0},1.53f,.21f,slate,slate);
        drum({0,.37f,0},1.51f,.025f,gold,gold);
        drum({0,.395f,0},1.46f,.036f,slate,slate);
        for(int i=0;i<6;++i){
            float sign=i%2==0?-1.f:1.f;
            int j=i/2;
            V o{sign*(2.14f+j*.91f),.001f,1.27f-j*1.17f+(i%2)*.21f};
            float h=.38f+.46f*j+(i%2)*.21f,r=.26f+.061f*j;
            drum(o,r*1.26f,h,slate,slate);
            drum(o+V{0,h,0},r*1.27f,.027f,i%2?gold:ice,slate);
            const Material variants[]={gold,porcelain,porcelain,teal,teal,copper};
            ball(o+V{0,h+.027f+r,0},r,variants[i]);
        }
        // Cove, light strips, bronze ribs, and a tiled floor with diffuse
        // occlusion at the pedestal feet. Both variants see identical geometry.
        solid({-25,-.1f,-6.8f},{25,15,-6.65f},{{.015f,.032f,.065f}});
        for(int i=-29;i<=29;++i){
            float x=i*.5f;
            Material rib=i%5?slate:gold;
            solid({x,-.1f,-6.45f},{x+.063f,8.f,-6.06f},rib);
            if(i%4==1||i%4==-1)solid({x+.09f,.18f,-6.36f},{x+.114f,5.92f,-6.3f},i%3?ice:lamp);
        }
        for(int x=-11;x<=10;++x)for(int z=-7;z<=6;++z){
            float r=std::sqrt((x+.5f)*(x+.5f)+(z+.5f)*(z+.5f));
            float shade=std::clamp((r-1)/3,.22f,1.f)*((x+z)%2?.82f:1.f);
            Material mat{{.071f*shade,.1f*shade,.128f*shade},.41f};
            solid({x+.004f,-.08f,z+.004f},{x+.996f,0,z+.996f},mat);
        }
    }
};

struct Vertex {float pos[4],color[4],normal[4];};
static_assert(sizeof(Vertex)==48);
// Vertex-baked contact lighting for the static Vulkan exhibit only. Sphere
// proxies approximate how much of the hemisphere and key light are blocked.
// The OpenGL scene uses the original mesh and evaluates its own live shadows.
struct ContactLight {
    struct Ball {V p;float radius;};
    std::vector<Ball> blockers;
    V key=unit({-.63f,1,.48f});
    ContactLight(){
        for(int j=0;j<64;++j)blockers.push_back({Mesh::knot(j*2*pi/64),.19f});
        for(int i=0;i<6;++i){
            int j=i/2;float sign=i%2==0?-1.f:1.f;
            V foot={sign*(2.14f+j*.91f),.001f,1.27f-j*1.17f+(i%2)*.21f};
            float h=.38f+.46f*j+(i%2)*.21f,r=.26f+.061f*j;
            blockers.push_back({foot+V{0,h+.027f+r,0},r});
            blockers.push_back({foot+V{0,h*.62f,0},r*1.19f});
            blockers.push_back({foot+V{0,.01f,0},r*1.24f});
        }
    }
    float evaluate(V p,V n)const{
        if(p.z<-5.9f)return .52f;
        float shadow=0,occlusion=0;
        for(const auto& ball:blockers){
            V diff=ball.p-p;
            float a=dot(diff,n);
            if(a<=.001f)continue;
            float d2=dot(diff,diff);
            float t=dot(diff,key);
            if(t>.02f){
                float d=std::sqrt(std::max(0.f,d2-t*t));
                shadow=std::max(shadow,std::clamp(.5f+(ball.radius-d)/(.015f+t*.37f),0.f,1.f));
            }
            float k=std::min(1.f,ball.radius*ball.radius/std::max(.00001f,d2));
            occlusion+=a/std::sqrt(d2)*k*(ball.radius<.2f?.23f:.73f);
        }
        float r=std::sqrt(p.x*p.x+p.z*p.z);
        if(p.y<.01f&&n.y>.9f){
            float foot=std::max(0.f,r-1.62f);
            occlusion+=2.1f*std::exp(-foot*4.f);
        }
        if(p.y<.8f&&n.y<0)occlusion+=std::max(0.f,.84f-p.y)*(-n.y);
        return std::clamp((1.f-.66f*shadow)*std::exp(-occlusion),.035f,1.f);
    }
};
inline std::vector<Vertex> scene(float aspect){
    Mesh mesh;mesh.build();
    const V eye{.78f,2.92f,7.37f},look{0,1.30f,.02f};
    V f=unit(look-eye),x=unit(cross(f,{0,1,0})),y=cross(x,f);
    std::vector<Vertex> vertices;vertices.reserve(mesh.points.size()+3);
    ContactLight lights;
    auto emit=[&](Point p){
        V a=p.position-eye,c=p.mat.base,n=p.normal;
        // Reserve [0,0.75] for visibility and (0.75,1] for emissive trim.
        if(p.mat.metal>.96f)c=mix({.008f,.22f,.34f},{.063f,.55f,.51f},std::clamp(p.mat.base.y,0.f,1.f));
        float packed=p.mat.glow>0?.75f+.25f*p.mat.glow:.75f*lights.evaluate(p.position,n);
        float z=dot(a,f);
        constexpr float nearClip=.12f,farClip=50.f,tanFov=.353f;
        // Vulkan [0,w] clip depth and positive viewport height.
        vertices.push_back({{dot(a,x)/(aspect*tanFov),-dot(a,y)/tanFov,farClip*(z-nearClip)/(farClip-nearClip),z},
                            {c.x,c.y,c.z,packed},
                            {.5f+.5f*dot(n,x),.5f+.5f*dot(n,y),.5f-.5f*dot(n,f),p.mat.metal}});
    };
    // Refine the deck and plinth lids for near-contact variation. Both pass
    // layouts share the exact same immutable buffer, including this refinement.
    auto subdivide=[&](auto&& self,Point a,Point b,Point c,int depth)->void{
        if(depth==0){emit(a);emit(b);emit(c);return;}
        auto midpoint=[](Point x,Point y){x.position=(x.position+y.position)*.5f;return x;};
        Point ab=midpoint(a,b),ac=midpoint(a,c),bc=midpoint(b,c);
        self(self,a,ab,ac,depth-1);self(self,ab,b,bc,depth-1);
        self(self,ac,bc,c,depth-1);self(self,ab,bc,ac,depth-1);
    };
    for(size_t j=0;j<mesh.points.size();j+=3){
        auto a=mesh.points[j],b=mesh.points[j+1],c=mesh.points[j+2];
        bool up=a.normal.y>.99999f&&b.normal.y>.99999f&&c.normal.y>.99999f;
        int level=0;
        if(up&&a.position.y<2&&a.position.z>-5.5f&&std::abs(a.position.x)<6.1f){
            level=a.position.y==0?3:a.position.y>.395f?2:0;
        }
        subdivide(subdivide,a,b,c,level);
    }
    for(auto p:{V{-1,-1,0},V{3,-1,0},V{-1,3,0}})vertices.push_back({{p.x,p.y,0,1},{},{}}); // lighting
    return vertices;
}
} // namespace orbit
