#include "validation.hpp"

namespace atria {
namespace {
struct ImagePair {
    vector<uint8_t> srgb;
    vector<float> hdr;
};
ImagePair renderPair(Renderer& r,const Settings& s) {
    constexpr int width=1280,height=720;
    r.render(s,width,height,true);
    ImagePair img;
    img.srgb=readPixels(r.targets.output);
    img.hdr.resize(img.srgb.size());
    glGetTextureImage(r.targets.hdr.color,0,GL_RGBA,GL_FLOAT,
                      static_cast<GLsizei>(img.hdr.size()*sizeof(float)),img.hdr.data());
    return img;
}

struct ErrorSummary {
    int changed=0, maxRGB=0, x=-1, y=-1;
    double mean=0.0;
    float maxHDR=0;
    bool pass() const { return maxRGB<=1 && mean<=.0001 && maxHDR<=.005f; }
};
ErrorSummary compareImages(const ImagePair& ref,const ImagePair& test) {
    ErrorSummary d;
    size_t nonzero=0;
    require(ref.srgb.size()==test.srgb.size() && ref.hdr.size()==test.hdr.size(),"Image size changed");
    for(size_t i=0;i<ref.hdr.size();i+=4) {
        int worst=0;
        for(int c=0;c<3;++c) {
            int error=std::abs(int(ref.srgb[i+c])-int(test.srgb[i+c]));
            worst=std::max(worst,error); d.mean+=error;
            float a=ref.hdr[i+c], b=test.hdr[i+c];
            require(std::isfinite(a)&&std::isfinite(b),"Nonfinite stability sample");
            nonzero+=a>.001f;
            if(std::abs(a-b)>d.maxHDR) {
                d.maxHDR=std::abs(a-b);
                d.x=int((i/4)%1280); d.y=719-int((i/4)/1280);
            }
        }
        d.changed+=worst>0;d.maxRGB=std::max(d.maxRGB,worst);
    }
    require(nonzero>100,"Empty view in stability run");
    d.mean/=3.0*double(ref.hdr.size()/4);
    return d;
}
}

void stability(Renderer& r,const fs::path& out) {
    int scene=namedPreset(r,"Afterglow");
    require(scene>=0,"The historic stability suite needs the Afterglow fixture. Use --validate for other scenes");
    // The primary camera exercises the folded mask near pixel (497,365).
    // Freeze both time and the camera for every comparison. Mode 1 visualizes
    // the length of the selected light list, so the two methods differ by design.
    std::ofstream table(out/"stability.csv"),stats(out/"stability-timing.csv");
    require(table.good()&&stats.good(),"Cannot write stability results");
    table<<"camera,samples,mode,step,path,changed_pixels,max_srgb_delta,mean_srgb_delta,max_hdr_delta,x,y,draw_calls,gpu_ms,pass\n";
    stats<<"samples,path,frames,median_ms,p95_ms\n";
    int checks=0,failures=0;
    for(int aa:{1,4}) {
        Settings s;
        s.select(scene,r.presets.at(scene));s.lights=512;s.samples=aa;s.markers=false;s.time=1.25f;
        const vec3 eye(1.2f,5.5f,.7f),look(-3.5f,1.1f,-.6f);
        s.camera.eye=eye;s.camera.look=look;
        vector<double> timings[2];
        auto check=[&](const ImagePair& reference,int step,bool clustered,bool moving) {
            s.path=clustered?RenderPath::Clustered:RenderPath::Forward;
            auto current=renderPair(r,s);
            const double ms=r.timer.latest.total();
            const auto d=compareImages(reference,current);
            table<<(moving?"moving":"fixed")<<','<<aa<<','<<s.viewMode<<','<<step<<','
                 <<(clustered?"clustered":"reference")<<','<<d.changed<<','<<d.maxRGB<<','
                 <<d.mean<<','<<d.maxHDR<<','<<d.x<<','<<d.y<<','<<r.drawCalls<<','<<ms<<','<<d.pass()<<std::endl;
            if(s.viewMode==0)timings[clustered?1:0].push_back(ms);
            ++checks;
            if(!d.pass()) {
                if(failures==0) {
                    savePng(out/"expected.png",1280,720,reference.srgb);
                    savePng(out/"actual.png",1280,720,current.srgb);
                }
                info("FAIL stability ",aa,"x mode=",s.viewMode," step=",step," clustered=",clustered,
                     " RGB=",d.maxRGB," HDR=",d.maxHDR," at ",d.x,",",d.y);
                ++failures;
            }
        };
        for(int mode:{0,7,6,3,5,4,8,2}) {
            s.viewMode=mode; s.path=RenderPath::Forward;
            const auto ref=renderPair(r,s);
            for(int i=0;i<12;++i) check(ref,i,i%4==1||i%4==2,false);
        }
        s.viewMode=0;
        for(int i=0;i<8;++i) {
            float t=(float(i)-3.5f)*.12f;
            s.camera.eye=eye+vec3(t,.05f*t,.35f*t);
            s.camera.look=look+vec3(.3f*t,.15f*t,-t);
            s.path=RenderPath::Forward;
            const auto ref=renderPair(r,s);
            check(ref,i,false,true);
            check(ref,i,true,true);
        }
        for(int k=0;k<2;k++) {
            auto& values=timings[k];
            std::sort(values.begin(),values.end());
            auto percentile=[&](double p){return values.at(size_t(std::ceil(p*double(values.size())))-1);};
            stats<<aa<<','<<(k?"clustered":"reference")<<','<<values.size()<<','
                 <<percentile(.5)<<','<<percentile(.95)<<std::endl;
        }
        info("Completed ",aa,"x stability: 96 fixed and 16 moving camera comparisons");
    }
    checkGL("Stability check");
    info("Stability: ",checks," checks, ",failures," failures");
    require(checks==224 && failures==0 && glErrors==0,"Camera stability regression");
    info("PASS masked geometry, stationary and moving, 1x and 4x MSAA");
}
} // namespace atria
