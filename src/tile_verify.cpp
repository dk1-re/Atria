#include "validation.hpp"

namespace atria {
// Validate projected frustum planes using the CPU camera and stored depth bands.
// For single sampling also compute independent bounds from the actual depth map.
// 4x uses all GPU samples and a separate comparison against full lighting.
void verifyTiles(const Renderer& r,const vector<Uint>& counts,const vector<Uint>& ids) {
    const auto& camera=r.frameCamera;
    const int w=r.targets.w,h=r.targets.h;
    const auto proj=camera.proj(float(w)/h);
    const int pitch=r.pixelsPerTile;
    auto edge=[&](int t,int n,int size) {
        return pitch?std::min(t*pitch,size):int(std::ceil(double(t)*size/n-.5));
    };
    vector<vec2> bands(r.cellCount);
    glGetNamedBufferSubData(r.tileDepth,0,GLsizeiptr(bands.size()*sizeof(vec2)),bands.data());
    vector<float> depth;
    if(r.targets.samples==1) {
        depth.resize(w*h);
        glGetTextureImage(r.targets.hdr.depth,0,GL_DEPTH_COMPONENT,GL_FLOAT,GLsizei(depth.size()*sizeof(float)),depth.data());
    }
    int errors=0;
    for(int i=0;i<r.cellCount;i++) {
        const int x=i%r.tilesX,y=i/r.tilesX;
        const int l=edge(x,r.tilesX,w),rr=edge(x+1,r.tilesX,w);
        const int b=edge(y,r.tilesY,h),t=edge(y+1,r.tilesY,h);
        const vec2 band=bands[i];
        const bool empty=band.y<band.x;
        require(std::isfinite(band.x)&&std::isfinite(band.y),"Invalid tile bounds");
        if(!depth.empty()) {
            double lo=1.,hi=-1.;
            for(int j=b;j<t;j++)for(int k=l;k<rr;k++) {
                const double d=depth[size_t(j)*w+k];
                if(d>=1.)continue;
                lo=std::min(lo,d);hi=std::max(hi,d);
            }
            require(empty==(hi<lo),"Empty tile visibility mismatch");
            if(!empty) {
                auto linear=[&](double d) {
                    double n=camera.nearClip,f=camera.farClip;
                    return n*f/(f-std::clamp(d,0.,1.)*(f-n));
                };
                auto nearDepth=linear(lo-.0000008)-.0003,farDepth=linear(hi+.0000008)+.0003;
                // Allow one more round of D24 conversion at a grazing far plane.
                require(band.x<=linear(lo)+.0003&&band.y+.0003>=linear(hi)
                    &&std::abs(band.x-nearDepth)<.0005+std::abs(linear(lo)-linear(lo-.000002))
                    &&std::abs(band.y-farDepth)<.0005+std::abs(linear(hi)-linear(hi+.000002)),
                    "Tile depth extent mismatch");
            }
        }
        if(empty) {require(counts[i]==0,"An empty tile has candidate lights");continue;}
        auto slopeX=[&](int pixel){return (2.*pixel/w-1.)/proj[0][0];};
        auto slopeY=[&](int pixel){return (2.*pixel/h-1.)/proj[1][1];};
        const glm::dvec3 planes[]={
            glm::normalize(glm::dvec3(1,0,slopeX(l))),glm::normalize(glm::dvec3(-1,0,-slopeX(rr))),
            glm::normalize(glm::dvec3(0,1,slopeY(b))),glm::normalize(glm::dvec3(0,-1,-slopeY(t)))
        };
        Uint found=0,low=0,high=0,stored=std::min(counts[i],Uint(capacity));
        const Uint* list=ids.data()+size_t(i)*capacity;
        for(Uint j=0;j<stored;j++)require(list[j]<r.lightData.size()&&(!j||list[j]>list[j-1]),"Tile ID out of order");
        for(Uint j=0;j<r.lightData.size();j++) {
            auto& light=r.lightData[j];
            const glm::dvec3 p(light.view);
            double margin=std::min(-p.z-band.x,band.y+p.z);
            for(auto& plane:planes)margin=std::min(margin,glm::dot(p,plane));
            margin+=light.sphere.w+.0001;
            low+=margin>.0002;high+=margin>=-.0002;
            if(found==stored&&counts[i]>capacity)continue;
            bool present=found<stored&&list[found]==j;
            if((present&&margin<-.0002)||(!present&&margin>.0002))errors++;
            found+=present;
        }
        require(counts[i]>=low&&counts[i]<=high,"Tile count disagrees with CPU");
    }
    require(!errors,"Tile membership disagrees with CPU");
    checkGL("Verifying tile depths and lists");
}
}
