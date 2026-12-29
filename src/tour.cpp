#include "tour.hpp"
namespace atria {
float tourLength(const Renderer& r) {
    float total=0;
    for(const auto& p:r.presets)total+=p.duration;
    return total;
}
void tourCamera(Settings& s,const Renderer& r,float seconds) {
    float t=std::fmod(std::max(0.f,seconds),tourLength(r));
    int index=0;
    while(index+1<int(r.presets.size()) && t>=r.presets[index].duration)
        t-=r.presets[index++].duration;
    const auto& p=r.presets[index];
    if(s.scene!=index)s.select(index,p);
    const auto& keys=p.keys;
    s.camera=p.camera;
    if(keys.empty())return;
    auto end=std::upper_bound(keys.begin(),keys.end(),t,
        [](float time,const CameraKey& k){return time<k.at;});
    if(end==keys.begin()){s.camera=keys.front().camera;return;}
    if(end==keys.end()){s.camera=keys.back().camera;return;}
    auto& a=*(end-1);
    auto& b=*end;
    float u=(t-a.at)/(b.at-a.at);
    s.camera.eye=glm::mix(a.camera.eye,b.camera.eye,u);
    s.camera.look=glm::mix(a.camera.look,b.camera.look,u);
    if(glm::length(glm::cross(s.camera.look-s.camera.eye,vec3(0,1,0)))<1.e-4f)
        s.camera.look=s.camera.eye+(a.camera.look-a.camera.eye);
    s.camera.fov=glm::mix(a.camera.fov,b.camera.fov,u);
}
void exportTour(Renderer& r,const fs::path& out,int w,int h,Settings s,int fps,bool framesOnly,int lights,bool hideMarkers,int budget) {
    const int mode=s.viewMode;
    s.select(0,r.presets[0]);
    std::ofstream telemetry(out/"tour.csv");
    telemetry<<"frame,seconds,scene,lights,path,view,samples,shadow_lights,redrawn,shadow_draws";
    for(int i=0;i<maxLocalShadows;++i)telemetry<<",mask"<<i;
    telemetry<<'\n';
    std::ofstream raw,overview,counts;
    Surface plan;
    if(s.showVisibility){
        require(s.submission!=Submission::Cpu,"The map requires indirect rendering");
        counts.open(out/"visibility.csv");
        counts<<"frame,seconds,candidates,frustum,occluded,retained,triangles,depth_calls,color_calls\n";
        if(!framesOnly)overview.open(out/"visibility.rgba",std::ios::binary);
        require(counts.good()&&(framesOnly||overview.good()),"Cannot open visibility stream");
    }
    if(!framesOnly) {
        raw.open(out/"tour.rgba",std::ios::binary);
        require(raw.good(),"Cannot open video stream");
    }
    int total=std::max(1,int(std::lround(tourLength(r)*fps)));
    for(int i=0;i<total;i++) {
        float t=float(i)/fps;
        s.time=t;tourCamera(s,r,t);s.time=t;
        s.viewMode=mode;
        if(hideMarkers)s.markers=false;
        if(budget>=0)s.shadowBudget=budget;
        if(lights>=0){require(lights<=s.lightLimit(),"Tour needs a light generator");s.lights=lights;}
        r.render(s,w,h);
        telemetry<<i<<','<<t<<','<<s.scene+1<<','<<s.lights<<','<<pathName(s.path)<<','<<mode<<','<<s.samples
                 <<','<<r.activeCubes<<','<<r.redrawnFaces<<','<<r.pointDraws;
        for(auto mask:r.redrawMask)telemetry<<','<<mask;
        telemetry<<'\n';
        auto px=readPixels(r.finalSurface());
        if(framesOnly)savePng(out/("shot-"+std::to_string(i)+".png"),w,h,px);
        else {
            raw.write(reinterpret_cast<char*>(px.data()),std::streamsize(px.size()));
            require(raw.good(),"Error writing video frames");
        }
        if(s.showVisibility){
            r.paintVisibility(plan);
            auto map=readPixels(plan);
            if(framesOnly)savePng(out/("map-"+std::to_string(i)+".png"),plan.width,plan.height,map);
            else {
                overview.write(reinterpret_cast<char*>(map.data()),std::streamsize(map.size()));
                require(overview.good(),"Cannot write visibility map");
            }
            auto stats=r.stream.inspect();
            counts<<i<<','<<t<<','<<stats.candidates<<','<<stats.culled<<','<<stats.occluded<<','
                  <<stats.emitted<<','<<stats.submittedTriangles<<','<<r.depthDraws<<','<<r.opaqueDraws<<'\n';
        }
        if((i+1)%fps==0)info("Shot ",i+1," / ",total);
    }
    telemetry.flush();require(telemetry.good(),"Cannot save frame metadata");
    if(!framesOnly){
        raw.flush();require(raw.good(),"Cannot flush video stream");
        if(s.showVisibility){overview.flush();require(overview.good(),"Cannot flush map stream");}
    }
    if(s.showVisibility){counts.flush();require(counts.good(),"Cannot save visibility metadata");}
}
}
