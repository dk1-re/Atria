#include "validation.hpp"
namespace atria {
namespace {
struct Bounds {vec3 lo,hi;};
Bounds cellBounds(const Camera& camera,float aspect,int x,int y,int z,int nx=gridX,int ny=gridY,int nz=gridZ) {
    // Reconstruct all eight corners independently of the shader's optimized formula.
    glm::dmat4 inv=glm::inverse(glm::dmat4(camera.proj(aspect)));
    Bounds box{vec3(1e6),vec3(-1e6)};
    for(int i=0;i<8;i++) {
        const double u=2.*(x+(i&1))/nx-1.,v=2.*(y+((i>>1)&1))/ny-1.;
        const double depth=camera.boundary(z+((i>>2)&1),nz);
        auto ray=inv*glm::dvec4(u,v,-1.,1.);
        vec3 p=vec3(ray*(-depth/ray.z));
        box.lo=glm::min(box.lo,p);box.hi=glm::max(box.hi,p);
    }
    return box;
}
struct Difference {int maximum=0,changed=0; double mean=0;};
Difference diff(const vector<uint8_t>& a,const vector<uint8_t>& b) {
    require(a.size()==b.size()&&!a.empty(),"Capture sizes");
    Difference d;
    for(size_t i=0;i<a.size();i+=4) {
        int worst=0;
        for(int c=0;c<3;++c) {
            int v=std::abs(int(a[i+c])-int(b[i+c]));
            d.mean+=v; worst=std::max(worst,v);
        }
        d.maximum=std::max(d.maximum,worst); d.changed+=worst>0;
    }
    d.mean/=3.*double(a.size()/4);
    return d;
}
vector<float> hdrRead(const Renderer& r) {
    const auto& t=r.targets;
    vector<float> data(size_t(t.w)*t.h*4);
    glGetTextureImage(t.hdr.color,0,GL_RGBA,GL_FLOAT,GLsizei(data.size()*sizeof(float)),data.data());
    for(float x:data) require(std::isfinite(x),"Nonfinite HDR pixel");
    return data;
}
double percentile(vector<double> data, double fraction) {
    std::sort(data.begin(),data.end());
    return data.at(size_t(std::ceil(fraction*double(data.size())))-1);
}
}
void testMath() {
    for(float first:{0.f,.16f,1.f,3.5f})for(float aspect: {.65f,1.f,1.77778f,2.4f}) {
        Camera camera;camera.firstSlice=first;
        require(camera.sliceAt(camera.nearClip)==0&&camera.sliceAt(camera.farClip)==gridZ-1,"Clip endpoints");
        if(first>0)require(camera.sliceAt(std::nextafter(first,0.f))==0&&camera.sliceAt(first)==1,"First layer boundary");
        for(float fov : {32.f,58.f,89.f}) {
            camera.fov=fov;
            auto inv=glm::inverse(camera.proj(aspect));
            for(int z=0;z<gridZ;++z) for(int y=0;y<gridY;++y) for(int x=0;x<gridX;++x) {
                auto box=cellBounds(camera,aspect,x,y,z);
                vec4 ray=inv*vec4(2*(x+.5f)/gridX-1,2*(y+.5f)/gridY-1,-1,1);
                float d=float(std::sqrt(camera.boundary(z)*camera.boundary(z+1)));
                vec3 p=vec3(ray)*(-d/ray.z);
                require(glm::all(glm::greaterThanEqual(p,box.lo))&&glm::all(glm::lessThanEqual(p,box.hi)),
                    "Cell does not contain projected center");
                require(camera.sliceAt(-p.z)==z,"Wrong logarithmic depth slice");
            }
        }
    }
    info("PASS projection: ",clusters*48," centers (4 splits, 4 aspect ratios, 3 fields of view)");
}
GridStats readGrid(const Renderer& r,bool verify) {
    vector<Uint> n(r.cellCount);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(r.counts,0,GLsizeiptr(n.size()*sizeof(Uint)),n.data());
    GridStats stats;
    for(Uint v:n) {
        require(v<=r.lightData.size(),"Corrupt count");
        stats.peak=std::max(stats.peak,v);stats.nonempty+=v!=0;
        stats.overflow+=v>capacity;stats.mean+=v;
    }
    if(r.compact()) {
        glGetNamedBufferSubData(r.dispatchList,0,sizeof(Uint),&stats.active);
        stats.mean/=std::max(1u,std::min(stats.active,Uint(r.slotLimit)));
    } else stats.mean/=r.cellCount;
    if(!verify) return stats;
    vector<Uint> ids(r.cellCount*capacity);
    glGetNamedBufferSubData(r.indices,0,GLsizeiptr(ids.size()*sizeof(Uint)),ids.data());
    if(r.tiled()) {
        verifyTiles(r,n,ids);return stats;
    }
    // Compare membership for every light, allowing only intersections that lie
    // within 0.2 mm of the AABB boundary to vary across floating point units.
    int nx=gridX,ny=gridY,nz=gridZ,used=clusters;
    vector<Uint> slots;
    if(r.compact()) {
        nx=fineX;ny=fineY;nz=fineZ;
        slots.resize(clusters+1);
        vector<Uint> lookup(fineCells);
        glGetNamedBufferSubData(r.dispatchList,0,slots.size()*sizeof(Uint),slots.data());
        glGetNamedBufferSubData(r.lookup,0,lookup.size()*sizeof(Uint),lookup.data());
        require(slots[0]<=fineCells,"Active cell count overflow");
        used=int(std::min(slots[0],Uint(r.slotLimit)));
        int mapped=0;
        for(Uint logical=0;logical<fineCells;++logical) {
            Uint word=lookup[logical];if(word==0xffffffffu)continue;
            int physical=int(word&65535);
            require(physical<used&&slots[1+physical]==logical&&(word>>16)==n[physical],"Invalid compact mapping");
            mapped++;
        }
        require(mapped==used,"Unreachable light lists");
        for(int c=used;c<clusters;++c)require(!n[c],"Stale light list");
    }
    vector<OccupiedBounds> spans;
    if(r.framePruning==Pruning::Visible) {
        spans.resize(clusters);
        glGetNamedBufferSubData(r.occupied,0,GLsizeiptr(spans.size()*sizeof(OccupiedBounds)),spans.data());
    }
    const auto projection=r.frameCamera.proj(float(r.targets.w)/r.targets.h);
    size_t differences=0;
    for(int c=0;c<used;c++) {
        int logical=r.compact()?int(slots[c+1]):c;
        int x=logical%nx,y=logical/nx%ny,z=logical/(nx*ny);
        auto box=cellBounds(r.frameCamera,float(r.targets.w)/r.targets.h,x,y,z,nx,ny,nz);
        vec2 low(x,y),high=low+1.f;
        vec2 dimensions(nx,ny);
        if(!spans.empty()) {
            const auto& span=spans[c];
            if(span.high.w<.5f) {require(n[c]==0,"Empty cluster has lights");continue;}
            low=vec2(span.low);high=vec2(span.high);dimensions=vec2(r.targets.w,r.targets.h);
            require(low.x>=0&&low.y>=0&&high.x<=dimensions.x&&high.y<=dimensions.y&&
                   low.x<high.x&&low.y<high.y&&span.low.z<=span.high.z,"Invalid occupied range");
        }
        vec2 tanHalf(1/projection[0][0],1/projection[1][1]);
        low=(2.f*low/dimensions-1.f)*tanHalf;
        high=(2.f*high/dimensions-1.f)*tanHalf;
        if(!spans.empty()){
            auto& span=spans[c];float a=span.low.z,b=span.high.z;
            box={vec3(glm::min(low*a,low*b),-b),vec3(glm::max(high*a,high*b),-a)};
        }
        const vec3 normals[4]={
            glm::normalize(vec3(1,0,low.x)),glm::normalize(vec3(-1,0,-high.x)),
            glm::normalize(vec3(0,1,low.y)),glm::normalize(vec3(0,-1,-high.y))
        };
        const Uint size=std::min(n[c],Uint(capacity));
        for(Uint j=0;j<size;j++) {
            auto id=ids[size_t(c)*capacity+j];
            require(id<r.lightData.size(),"Invalid light ID");
            if(j>0) require(id>ids[size_t(c)*capacity+j-1],"Duplicate or unordered index");
        }
        size_t j=0;Uint guaranteed=0,possible=0;
        for(Uint k=0;k<r.lightData.size();k++) {
            auto& light=r.lightData[k];
            vec3 p(light.view);
            float d=glm::length(p-glm::clamp(p,box.lo,box.hi))-light.sphere.w-.0001f;
            if(r.framePruning!=Pruning::Box)for(const auto& plane:normals)
                d=std::max(d,-glm::dot(p,plane)-light.sphere.w-.0001f);
            guaranteed+=d<-.0002f;possible+=d<=.0002f;
            if(j==size && n[c]>capacity) continue;
            bool listed=j<size&&ids[size_t(c)*capacity+j]==k;
            if((listed&&d>.0002f)||(!listed&&d<-.0002f)) ++differences;
            j+=listed;
        }
        require(n[c]>=guaranteed&&n[c]<=possible,"Cluster count disagrees with CPU");
    }
    require(differences==0,"Missing or extra IDs against CPU reference");
    return stats;
}
int namedPreset(const Renderer& r,const string& name) {
    auto it=std::find_if(r.presets.begin(),r.presets.end(),[&](const auto& p){return p.name==name;});
    return it==r.presets.end()?-1:int(it-r.presets.begin());
}
void validateConfigured(Renderer& r,const fs::path& out,const Settings& scene) {
    std::ofstream csv(out/"validation.csv");
    require(csv.good(),"Cannot write validation.csv");
    csv<<"scene,lights,width,height,samples,peak,overflow,mean_candidates,changed_pixels,max_srgb_delta,mean_srgb_delta,max_hdr_delta\n";
    constexpr int width=640,height=360;
    for(int aa:{1,4}) {
        Settings s=scene;s.setSamples(aa);s.viewMode=0;r.temporal.invalidate();
        if(!s.usesLists())s.path=RenderPath::Clustered;
        r.render(s,width,height,true);
        auto stats=readGrid(r,true);
        auto a=readPixels(r.targets.output);auto ha=hdrRead(r);
        s.path=RenderPath::Forward;r.temporal.invalidate();r.render(s,width,height,true);
        auto b=readPixels(r.targets.output);auto hb=hdrRead(r);
        auto d=diff(a,b);
        float hdr=0;
        for(size_t i=0;i<ha.size();i++)if(i%4!=3)hdr=std::max(hdr,std::abs(ha[i]-hb[i]));
        csv<<s.scene+1<<','<<s.lights<<','<<width<<','<<height<<','<<aa<<','<<stats.peak<<','<<stats.overflow
           <<','<<stats.mean<<','<<d.changed<<','<<d.maximum<<','<<d.mean<<','<<hdr<<std::endl;
        info(s.name," ",aa,"x | RGB max ",d.maximum," | changed ",d.changed," | HDR max ",hdr);
        if(d.maximum>1||d.mean>.0001||hdr>.005f) {
            savePng(out/"failed-clustered.png",width,height,a);
            savePng(out/"failed-reference.png",width,height,b);
            throw std::runtime_error("Configured scene: light culling mismatch");
        }
    }
    checkGL("Configured scene");
    info("PASS configured scene A/B");
}
void validate(Renderer& r,const fs::path& out) {
    const int index[]={namedPreset(r,"Aurelia"),namedPreset(r,"Afterglow"),namedPreset(r,"Flight"),namedPreset(r,"Alloy")};
    testMath();
    std::ofstream csv(out/"validation.csv");
    csv<<"scene,lights,width,height,samples,peak,overflow,mean_candidates,changed_pixels,max_srgb_delta,mean_srgb_delta,max_hdr_delta\n";
    struct Case {int scene,lights,w,h,aa; float time,offset;};
    const Case cases[]={
        {0,0,320,192,1,0,0},{0,1,387,227,1,.55f,0},{1,192,640,360,1,0,0},
        {1,512,413,271,1,2.1f,-2},{0,256,512,288,4,4.f,-1.45f},
        {2,3,320,400,1,1.4f,0},{3,4,384,216,4,2.7f,0},
        {3,320,297,203,1,0,0},{1,2048,240,135,1,7.5f,1.25f}};
    int overflows=0;
    for(auto t:cases) {
        Settings s;s.select(index[t.scene],r.presets.at(index[t.scene]));
        s.lights=t.lights;s.samples=t.aa;s.time=t.time;s.camera.eye.x+=t.offset;
        s.sunTurn=7.f*t.time;
        r.render(s,t.w,t.h,true);
        auto grid=readGrid(r,true);overflows+=grid.overflow;
        auto a=readPixels(r.targets.output);auto ha=hdrRead(r);
        if(t.lights==192) savePng(out/"clustered.png",t.w,t.h,a);
        s.path=RenderPath::Forward;r.render(s,t.w,t.h,true);
        auto b=readPixels(r.targets.output);auto hb=hdrRead(r);
        if(t.lights==192) savePng(out/"reference.png",t.w,t.h,b);
        auto diff8=diff(a,b);
        float maxHDR=0;int valid=0;
        for(size_t i=0;i<ha.size();i++) {
            if(i%4==3)continue;
            maxHDR=std::max(maxHDR,std::abs(ha[i]-hb[i]));
            valid+=ha[i]>.01f;
        }
        require(valid>t.w*t.h/6,"Empty HDR surface");
        csv<<s.scene+1<<','<<t.lights<<','<<t.w<<','<<t.h<<','<<t.aa<<','<<grid.peak<<','<<grid.overflow<<','
           <<grid.mean<<','<<diff8.changed<<','<<diff8.maximum<<','<<diff8.mean<<','<<maxHDR<<std::endl;
        info("A/B ",t.lights," lights | peak ",grid.peak," | overflow ",grid.overflow," | RGB max ",diff8.maximum,
            " | changed ",diff8.changed," | HDR max ",maxHDR);
        if(diff8.maximum>1 || diff8.mean>.0001 || maxHDR>.005f) {
            savePng(out/"failed-clustered.png",t.w,t.h,a);
            savePng(out/"failed-reference.png",t.w,t.h,b);
            throw std::runtime_error("Cluster/reference pixel mismatch");
        }
    }
    require(overflows>0,"Overflow path was not exercised");
    Settings s;s.select(index[1],r.presets.at(index[1]));
    auto frame=[&](const Settings& settings){
        r.render(settings,426,240,true);
        return readPixels(r.targets.output);
    };
    auto base=frame(s);
    Uint updates=r.sunUpdates;
    auto same=frame(s);
    require(r.sunUpdates==updates && diff(same,base).maximum==0,"Static shadow cache");
    auto moving=s;
    moving.cycleSun=true;moving.time=1.f;
    auto moved=frame(moving);
    require(r.sunUpdates==updates+1 && diff(moved,base).changed>80,"Sun cache invalidation");
    auto restored=frame(s);
    require(r.sunUpdates==updates+2 && diff(restored,base).maximum==0,"Sun map restoration");
    info("PASS static shadow reuse and light invalidation");
    auto check=[&](const char* name,auto mutate) {
        Settings variant=s;mutate(variant);
        auto delta=diff(base,frame(variant));
        require(delta.changed>80,string(name)+" did not affect the image");
        info("PASS ",name,": ",delta.changed," changed pixels");
    };
    check("shadows",[](Settings& v){v.shadows=false;});
    check("local shadows",[](Settings& v){v.localShadows=false;});
    check("ambient occlusion",[](Settings& v){v.ssao=false;});
    check("bloom",[](Settings& v){v.bloom=0;});
    check("IBL",[](Settings& v){v.ibl=false;});
    check("normal maps",[](Settings& v){v.normalMap=false;});
    check("volume",[](Settings& v){v.fog=0;});
    check("moving lights",[](Settings& v){v.time=3.2f;});
    check("sun rotation",[](Settings& v){v.sunTurn=65;});
    for(int i=1;i<=8;++i)check("diagnostic",[i](Settings& v){v.viewMode=i;});
    r.reload();
    auto again=frame(s);
    require(diff(base,again).maximum<=1,"Reload changed output");
    checkGL("Validation");
    require(glErrors==0,"Graphics API reported errors");
    info("PASS all GPU checks");
}
void benchmark(Renderer& r,const fs::path& out,int w,int h,int repeats,float first) {
    std::ofstream raw(out/"samples.csv"),csv(out/"benchmark.csv");
    require(raw.good()&&csv.good(),"Cannot write measurements");
    raw<<"lights,path,iteration,shadow_ms,depth_ms,cluster_ms,ao_fog_ms,shading_ms,post_ms,gpu_ms\n";
    csv<<"width,height,lights,path,samples,shadow_ms,depth_ms,cluster_ms,ao_fog_ms,shading_ms,post_ms,gpu_median_ms,gpu_p95_ms,peak,overflow,mean_candidates,max_rgb_error\n";
    int selected=namedPreset(r,"Afterglow");
    if(selected<0)selected=r.startup;
    require(r.presets.at(selected).lightLimit()>=1024,"The benchmark needs a generator or at least 1024 authored lights");
    info("Benchmark scene: ",r.presets.at(selected).name);
    for(int n:{32,128,256,512,1024}) {
        Settings s;s.select(selected,r.presets.at(selected));s.lights=n;s.time=1.25f;s.samples=1;
        if(first>=0)s.camera.firstSlice=first;
        s.markers=false;
        vector<Timings> results[2];vector<uint8_t> images[2];
        GridStats stats;
        for(int i=-4;i<repeats;i++) {
            for(int j=0;j<2;j++) {
                int k=j^((i+4)%2);s.path=k?RenderPath::Clustered:RenderPath::Forward;
                r.render(s,w,h,true);
                if(i<0)continue;
                auto value=r.timer.latest;
                results[k].push_back(value);
                raw<<n<<','<<(k?"clustered":"reference")<<','<<i;
                for(auto m:value.ms)raw<<','<<m;
                raw<<','<<value.total()<<'\n';
                if(i==repeats-1) {
                    images[k]=readPixels(r.targets.output);
                    if(k)stats=readGrid(r,true);
                }
            }
        }
        auto d=diff(images[0],images[1]);
        require(d.maximum<=1&&d.mean<.0001,"Benchmark paths do not match");
        for(int k=0;k<2;k++){
            csv<<w<<','<<h<<','<<n<<','<<(k?"clustered":"reference")<<','<<repeats;
            for(int i=0;i<Timings::stages;i++) {
                vector<double> data;
                for(auto& sample:results[k]) data.push_back(sample.ms[i]);
                csv<<','<<percentile(data,.5);
            }
            vector<double> totals;for(auto& v:results[k]) totals.push_back(v.total());
            csv<<','<<percentile(totals,.5)<<','<<percentile(totals,.95)<<','<<(k?stats.peak:n)<<','
               <<(k?stats.overflow:0)<<','<<(k?stats.mean:n)<<','<<d.maximum<<std::endl;
            info(n," ",(k?"clustered ":"reference "),fixed(percentile(totals,.5))," ms, p95 ",fixed(percentile(totals,.95)));
        }
        raw.flush();
    }
    require(glErrors==0,"GL errors in benchmark");
}
} // namespace atria
