#include "../src/validation.hpp"
#include "../src/device.hpp"
#include <bit>

namespace atria {
namespace {
using Pixels=vector<uint8_t>;
Settings fixture() {
    auto doc=loadGallery(root/"scenes"/"embers.json");
    Settings s;s.select(0,doc.scenes.at(0));
    require(s.pointLights.size()>=4&&s.models.size()>=3,"Need the supplied Embers fixture");
    for(int i=0;i<4;i++)
        require(s.pointLights[i].castsShadow&&s.pointLights[i].marker==Marker::Flame,"Four eligible braziers");
    return s;
}
vector<Uint> cubePixels(const Renderer& r) {
    require(r.activeCubes==r.allocatedCubes,"Unexpected number of allocated cubes");
    if(!r.activeCubes) {
        require(!r.pointShadow.id,"Budget zero retained storage");
        return {};
    }
    GLint layers=0;
    glGetTextureLevelParameteriv(r.pointShadow,0,GL_TEXTURE_DEPTH,&layers);
    require(layers==r.activeCubes*6,"Texture layer count");
    vector<Uint> z(size_t(layers)*r.pointSize*r.pointSize);
    glGetTextureImage(r.pointShadow,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,
                      GLsizei(z.size()*sizeof(Uint)),z.data());
    checkGL("Cube readback");
    return z;
}
int totalFaces(const Renderer& r) {
    int count=0;
    for(int i=0;i<maxLocalShadows;i++) {
        require((r.redrawMask[i]>>6)==0,"Cube face mask");
        if(i>=r.activeCubes)require(r.redrawMask[i]==0,"Inactive slot redrawn");
        count+=std::popcount(r.redrawMask[i]);
    }
    return count;
}
void memoryColumns(std::ostream& out,const GpuMemory& m) {
    if(m.available)out<<m.local;
    out<<',';
    if(m.hasNonlocal)out<<m.nonlocal;
}
void offscreenCamera(Settings& s) {
    s.camera.eye={1.7f,1.18f,-.28f};s.camera.look={.18f,.16f,-.28f};
    s.camera.fov=68;
}
} // namespace
void testShadows(Renderer& r,const fs::path& out) {
    auto s=fixture();
    std::ofstream csv(out/"shadow-checks.csv");
    require(csv.good(),"Write shadow validation");
    csv<<"operation,budget,lights,active,faces,mask_1,mask_2,mask_3,mask_4,draws,glass,sun,point_ms,d24_bytes,dxgi_local_bytes,dxgi_nonlocal_bytes,different_texels,different_channels\n";
    constexpr int w=640,h=360;
    int cases=0,crossingFaces=0;
    auto check=[&](string op,int expected=-1) {
        r.render(s,w,h,true);
        const int faces=r.redrawnFaces;
        if(op.starts_with("cross_"))crossingFaces+=faces;
        if(op=="faces_motion"||op=="offscreen_moved")require(faces>0&&faces<12,"Expected partial cube updates");
        info(op," | ",r.activeCubes," maps, ",faces," faces, ",r.pointDraws," depth draws, lenses ",r.glassDraws);
        require(faces==totalFaces(r)&&(expected<0||faces==expected),op+": wrong face count");
        auto depth=cubePixels(r);auto color=readPixels(r.targets.output);
        const auto memory=gpuMemory();
        csv<<op<<','<<s.shadowBudget<<','<<s.lights<<','<<r.activeCubes<<','<<faces;
        for(auto m:r.redrawMask)csv<<','<<m;
        csv<<','<<r.pointDraws<<','<<r.glassDraws<<','<<r.sunRebuilt<<','<<r.timer.latest.localMs<<','<<r.shadowPayload()<<',';
        memoryColumns(csv,memory);
        // Full, independent redraw of every face, including previously clean
        // faces. Restore only the metadata after both complete images match.
        auto stamps=r.pointCache;
        auto probe=s;probe.faceCache=false;r.invalidateShadows();
        r.render(probe,w,h,true);
        require(r.redrawnFaces==6*r.activeCubes,"Incomplete reference");
        auto fresh=cubePixels(r);auto pixels=readPixels(r.targets.output);
        require(depth.size()==fresh.size()&&color.size()==pixels.size(),"Reference size");
        size_t depthErrors=0,colorErrors=0;
        for(size_t i=0;i<depth.size();i++)depthErrors+=depth[i]!=fresh[i];
        for(size_t i=0;i<color.size();i++)colorErrors+=color[i]!=pixels[i];
        csv<<','<<depthErrors<<','<<colorErrors<<std::endl;
        require(depthErrors==0&&colorErrors==0,op+": stale cube face or shaded pixel");
        r.pointCache=std::move(stamps);
        ++cases;
        return depth;
    };
    s.shadowBudget=0;check("budget0",0);
    s.shadowBudget=2;check("budget2",12);
    s.shadowBudget=4;check("budget4",24);check("static",0);
    s.pointLights[1].intensity*=.5f;s.pointLights[2].color={.4f,.3f,.9f};check("radiance",0);
    s.camera.eye.y+=.4f;check("camera",0);
    s.lights=512;check("lights512",0);
    s.lights=30;s.pointLights[0].position.x-=.24f;check("source",6);
    s.pointLights[2].radius-=.33f;check("radius",6);
    s.pointLights[1].castsShadow=false;check("demote",18);
    s.pointLights[5].castsShadow=true;check("promote",24);
    s.lights=1;check("one_light",6);s.lights=0;check("no_lights",0);
    s=fixture();s.localShadows=false;check("disabled",0);
    s.localShadows=true;s.time=6;auto left=check("left",24);
    s.time=2;auto right=check("right");
    for(int i:{0,1})s.models[i].castsShadow=false;
    auto empty=check("uncast");
    size_t restored=0,added=0;
    for(size_t i=0;i<left.size();i++) {
        restored+=left[i]<empty[i]&&right[i]==empty[i];
        added+=right[i]<empty[i]&&left[i]==empty[i];
    }
    info("Old position cleared ",restored," depth texels; new position occluded ",added);
    require(restored>100&&added>100,"Object did not leave an old shadow and create a new one");
    s=fixture();s.time=2;check("returned");
    for(int i:{0,1})s.models[i].position.x=14;
    require(check("outside_range")==empty,"Caster left false occlusion behind");
    s=fixture();s.time=6;require(check("enter_range")==left,"Shadow not restored on entry");
    for(int frame=0;frame<=8;++frame) {
        s.time=6.f+(frame+1)*.425f;
        check("cross_"+std::to_string(frame));
    }
    require(crossingFaces>0&&crossingFaces<108,"No face savings across the moving trajectory");
    s.shadows=false;offscreenCamera(s);s.time=0;
    check("behind_camera");
    require(r.glassDraws==0,"Offscreen fixture still draws a lens");
    auto withCaster=readPixels(r.targets.output);
    s.models[0].castsShadow=s.models[1].castsShadow=false;
    check("offscreen_removed");
    auto noCaster=readPixels(r.targets.output);
    size_t affected=0;
    for(size_t i=0;i<withCaster.size();i+=4)
        affected+=withCaster[i]!=noCaster[i]||withCaster[i+1]!=noCaster[i+1]||withCaster[i+2]!=noCaster[i+2];
    info("Visible pixels shadowed by off-screen casters: ",affected);
    require(affected>100,"Offscreen shadow fixture has no visible effect");
    s.models[0].castsShadow=s.models[1].castsShadow=true;
    s.time=.7f;check("offscreen_moved");
    s=fixture();s.samples=4;s.time=2.3f;check("msaa");
    s.viewMode=9;s.shadowProbe=1;check("inspection",0);
    s.viewMode=0;s.faceCache=false;s.time=.45f;check("whole_transition");
    s.time=.65f;check("whole_motion",12);
    s.faceCache=true;s.time=.75f;check("faces_transition");
    s.time=.78f;check("faces_motion");
    // When the light is enclosed by the object, every face is a candidate.
    s.pointLights[0].position=vec3(r.items[0].bounds.hi+r.items[0].bounds.lo)*.5f;
    check("inside",6);
    s=fixture();s.time=1.75f;
    auto path=out/("motion-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".json");
    exportPreset(s,path);
    auto reloaded=loadGallery(path).scenes.at(0);
    for(int index:{0,1})for(float time:{0.f,1.75f,2.f,6.f,8.f}) {
        require(s.models[index].transform(time)==reloaded.models.at(index).transform(time),"Motion export changed transform");
    }
    require(s.models[0].transform(0)!=s.models[0].transform(2),"Motion field not evaluated");
    checkGL("Shadow suite");
    require(!glErrors,"GL reported errors");
    info("PASS ",cases," shadow cases, every depth texel and RGBA channel matched forced redraw");
}
namespace {
struct ShadowSample {
    double point,allShadows,frame;
    int faces,draws;
};
double ranked(vector<double> values,double fraction) {
    std::sort(values.begin(),values.end());
    return values.at(size_t(std::ceil(fraction*values.size()))-1);
}
}
void benchmarkShadows(Renderer& r,const fs::path& out,int w,int h,int repeats) {
    auto base=fixture();
    std::ofstream rows(out/"shadow-samples.csv"),summary(out/"shadow-benchmark.csv");
    require(rows.good()&&summary.good(),"Cannot open shadow measurements");
    rows<<std::setprecision(10);
    summary<<std::setprecision(10);
    rows<<"case,budget,policy,iteration,width,height,time,lights,active,point_faces,point_draws,mask_1,mask_2,mask_3,mask_4,sun_dirty,visible_lenses,point_ms,shadow_ms,frame_ms,d24_bytes,dxgi_local_bytes,dxgi_nonlocal_bytes\n";
    summary<<"case,budget,policy,count,faces_mean,draws_mean,point_ms,point_p95_ms,shadow_ms,frame_ms,frame_p95_ms,d24_bytes,comparisons\n";
    int group=0;
    for(int budget:{0,2,4})for(string setup:{"static","moving","offscreen"}) {
        Settings s=base;s.shadowBudget=budget;
        if(setup=="offscreen")offscreenCamera(s);
        std::array<vector<ShadowSample>,2> data;
        int comparisons=0;
        // Alternate small blocks and replay the identical motion on each
        // policy. Three pre-roll frames restore the cache at the block boundary.
        for(int first=0;first<repeats;first+=8) {
            const int end=std::min(repeats,first+8);
            Pixels previous;
            for(int order=0;order<2;order++) {
                const int k=order^((group+first/8)&1);
                s.faceCache=k!=0;
                const char* policy=k?"faces":"cube";
                r.invalidateShadows();
                for(int i=first-3;i<end;i++) {
                    s.time=setup=="static"?1.25f:6.f+4.f*(i+.5f)/float(repeats);
                    r.render(s,w,h,true);
                    if(i<first)continue;
                    require(r.activeCubes==budget&&s.lights==base.lights,"Shadow budget changed active light count");
                    require(totalFaces(r)==r.redrawnFaces,"Inconsistent face count");
                    if(setup=="offscreen")require(r.glassDraws==0,"Caster should be behind camera");
                    if(setup=="static"||!budget)require(r.redrawnFaces==0,"Expected cached shadows");
                    auto t=r.timer.latest;
                    const auto memory=gpuMemory();
                    data[k].push_back({t.localMs,t.ms[0],t.total(),r.redrawnFaces,r.pointDraws});
                    rows<<setup<<','<<budget<<','<<policy<<','<<i<<','<<w<<','<<h<<','<<s.time<<','<<s.lights<<','
                        <<r.activeCubes<<','<<r.redrawnFaces<<','<<r.pointDraws;
                    for(auto m:r.redrawMask)rows<<','<<m;
                    rows<<','<<r.sunRebuilt<<','<<r.glassDraws<<','<<t.localMs<<','<<t.ms[0]<<','<<t.total()
                        <<','<<r.shadowPayload()<<',';
                    memoryColumns(rows,memory);rows<<'\n';
                }
                auto current=readPixels(r.targets.output);
                if(!order)previous=std::move(current);
                else {
                    require(current==previous,"Face scheduling altered a benchmark frame");
                    ++comparisons;
                }
            }
        }
        ++group;
        for(int k=0;k<2;k++) {
            vector<double> local,total,shadow;
            double faces=0,draws=0;
            require(int(data[k].size())==repeats,"Missing samples");
            for(auto& row:data[k]) {
                local.push_back(row.point);total.push_back(row.frame);shadow.push_back(row.allShadows);
                faces+=row.faces;draws+=row.draws;
            }
            auto policy=k?"faces":"cube";
            summary<<setup<<','<<budget<<','<<policy<<','<<repeats<<','<<faces/repeats<<','<<draws/repeats<<','
                   <<ranked(local,.5)<<','<<ranked(local,.95)<<','<<ranked(shadow,.5)<<','
                   <<ranked(total,.5)<<','<<ranked(total,.95)<<','<<r.shadowPayload()<<','<<comparisons<<std::endl;
            info(setup," / ",budget," / ",policy," | faces ",fixed(faces/repeats)," point ms ",
                 fixed(ranked(local,.5),3)," P95 ",fixed(ranked(local,.95),3));
        }
    }
    require(glErrors==0&&rows.good()&&summary.good(),"Error during shadow benchmark");
    info("PASS ",18*repeats," shadow frames");
}
} // namespace atria
