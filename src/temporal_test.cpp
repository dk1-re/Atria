#include "effect_tests.hpp"
namespace atria {
namespace {
using Bytes=std::array<uint8_t,4>;
void checkReprojection(Renderer& r,const char* label,const Camera& prev,
                       const vector<mat4>& oldWorld,std::ofstream& log,bool moving,bool cameraOnly=false){
    int w=r.targets.w,h=r.targets.h;
    auto velocities=download<vec4>(r.temporal.velocity,w,h);
    auto depth=download<float>(r.targets.hdr.depth,w,h,GL_DEPTH_COMPONENT);
    auto owners=download<Uint>(r.targets.owner.color,w,h,GL_RED_INTEGER,GL_UNSIGNED_INT);
    auto weights=download<Bytes>(r.temporal.diagnostic,w,h,GL_RGBA,GL_UNSIGNED_BYTE);
    auto history=download<vec4>(r.temporal.history[r.temporal.read].color,w,h);
    auto screenToWorld=glm::inverse(glm::dmat4(r.vp));
    const glm::dmat4 previous(prev.proj(float(w)/h)*prev.view());
    vector<glm::dmat4> transforms;
    for(size_t j=0;j<r.items.size();++j)
        transforms.push_back(previous*glm::dmat4(oldWorld.at(j))*glm::inverse(glm::dmat4(r.items[j].transform))*screenToWorld);
    const glm::dvec2 size(w,h),jitter(r.frameCamera.jitter);
    double sum=0,peak=0,peakZ=0,distance=0,weight=0;
    size_t count=0,moved=0,rejected=0,fullyRejected=0;
    vector<size_t> movingPixels(r.items.size(),0),visiblePixels(r.items.size(),0);
    for(size_t i=0;i<owners.size();++i){
        for(int k=0;k<4;k++)require(std::isfinite(history[i][k])&&history[i][k]>=0,"Invalid HDR history");
        weight+=weights[i][2]/255.;
        if(!weights[i][3]){
            ++rejected;
            if(weights[i][2]==0)++fullyRejected;
        }
        if(!owners[i]){require(depth[i]==1,"Missing motion at visible depth");continue;}
        size_t j=0;
        while(j+1<r.items.size()&&r.items[j+1].firstTriangle<=owners[i])++j;
        glm::dvec2 xy(double(i%w)+.5,double(i/w)+.5);
        glm::dvec4 clip(xy/size*2.-1.,depth[i]*2.-1.,1.);
        auto old=transforms.at(j)*clip;
        auto expected=(glm::dvec2(old)/old.w*.5+.5+jitter)*size-xy;
        double err=glm::length(expected-glm::dvec2(velocities[i]));
        const double invW=(screenToWorld*clip).w;
        const double dz=std::abs(old.w/invW-velocities[i].z);
        require(std::isfinite(err)&&std::isfinite(dz)&&velocities[i].w>.5,"Invalid vector");
        sum+=err;++count;
        peak=std::max(peak,err);peakZ=std::max(peakZ,dz);
        double speed=glm::length(glm::dvec2(velocities[i]));
        distance=std::max(speed,distance);
        ++visiblePixels[j];
        if(speed>.25){++moved;++movingPixels[j];}
        if(moving&&!cameraOnly&&oldWorld[j]==r.items[j].transform)
            require(speed<.02,"Static instance picked up another object's velocity");
    }
    if(moving&&!cameraOnly)for(size_t j=0;j<r.items.size();++j){
        const bool rigid=oldWorld[j]!=r.items[j].transform;
        info(label," object ",j," | moving ",movingPixels[j]," / ",visiblePixels[j]);
        require(visiblePixels[j]>32&&(!rigid||movingPixels[j]>32),"Rigid fixture did not exercise every interval");
    }
    require(count>3000&&fullyRejected==rejected,"Missing visibility or leaking rejected history");
    double reuse=weight/weights.size();
    log<<label<<','<<count<<','<<moved<<','<<sum/count<<','<<peak<<','<<peakZ<<','<<distance
       <<','<<rejected<<','<<reuse<<','<<r.temporal.age<<'\n';
    info(label," | motion ",moved," / ",count," max error ",peak," px, ",peakZ," m | rejected ",rejected," weight ",reuse);
    require(peak<.06&&peakZ<.12&&sum/count<.006,"Reprojection differs from CPU reference");
    require(moving?moved>1000:distance<.02,"Motion test did not exercise intended case");
    require(r.temporal.age>1?reuse>.23:reuse==0,"History weight after reset or warm-up");
    if(moving)require(rejected>100,"Missing disocclusion rejection");
}
vector<mat4> transforms(const Settings& s){
    vector<mat4> poses;
    for(const auto& m:s.models)if(m.visible)poses.push_back(m.transform(s.time));
    return poses;
}
}
void testTemporal(Renderer& r,const fs::path& out) {
    constexpr int w=389,h=223;
    auto s=studioPair();s.chooseAA(2);
    std::ofstream log(out/"motion.csv");
    log<<"case,visible,moving,mean_px,max_px,max_depth_m,peak_motion_px,rejected,mean_weight,age\n";
    auto render=[&]{r.render(s,w,h,true);};
    vec2 sum(0);
    for(int i=0;i<8;++i){
        auto p=Temporal::offset(i);sum+=p;
        require(std::abs(p.x)<=.5&&std::abs(p.y)<=.5,"Jitter amplitude");
        for(int j=0;j<i;++j)require(Temporal::offset(j)!=p,"Duplicate phase");
    }
    require(glm::length(sum)<1.e-5f&&Temporal::offset(8)==Temporal::offset(0),"Unbalanced jitter");
    render();
    auto cold=readPixels(r.targets.output);
    checkReprojection(r,"first",s.camera,transforms(s),log,false);
    for(int i=0;i<15;++i)render();
    checkReprojection(r,"static",s.camera,transforms(s),log,false);
    savePng(out/"static.png",w,h,readPixels(r.targets.output));
    auto prior=transforms(s);
    s.models[0].position+=vec3(.02f,0,.21f);s.models[0].rotation.y+=6;
    s.inspect=Inspect::Velocity;
    render();
    checkReprojection(r,"rigid",s.camera,prior,log,true);
    savePng(out/"rigid.png",w,h,readPixels(r.targets.output));
    Camera before=s.camera;
    s.camera.eye+=vec3(.1f,.043f,-.14f);s.camera.look.y+=.04f;
    s.inspect=Inspect::History;render();
    checkReprojection(r,"camera",before,transforms(s),log,true,true);
    savePng(out/"weights.png",w,h,readPixels(r.targets.output));
    s.inspect=Inspect::Final;
    s.camera.eye.x+=3;render();require(r.temporal.age==1,"Camera cut reused history");
    s=studioPair();s.chooseAA(2);
    render();require(r.temporal.age==1&&cold==readPixels(r.targets.output),"Cold restart mismatch");
    render();s.time=2;render();require(r.temporal.age==1,"Seek reused history");
    render();s.models[1].visible=false;render();require(r.temporal.age==1,"Visibility change reused history");
    r.render(s,w+2,h+4,true);require(r.temporal.age==1,"Resize reused history");
    s.chooseAA(3);render();require(!r.temporal.active&&!r.temporal.velocity.id,"MSAA retained temporal targets");
    s.chooseAA(2);render();require(r.temporal.age==1,"AA switch reused history");
    s.viewMode=3;render();require(!r.temporal.active&&r.frameCamera.jitter==vec2(0),"Jitter in material mode");
    s.viewMode=0;s=studioPair();s.chooseAA(2);s.lights=96;
    // Equal jitter, identical projection and motion for the all-lights and list paths.
    for(int k=0;k<6;++k){
        s.path=k==0?RenderPath::Tiled:k==1?RenderPath::Clustered:RenderPath::Deferred;
        s.pruning=k<2?Pruning::Box:Pruning(k-2);s.packed=(k%2)==0;s.resolveAll=false;
        auto sequence=[&](){
            r.temporal.invalidate();
            for(int j=0;j<8;++j)render();
            return readPixels(r.targets.output);
        };
        auto list=sequence();
        if(s.deferred())s.resolveAll=true;else s.path=RenderPath::Forward;
        auto reference=sequence();
        double diff=errorRGB(list,reference);
        info("Jittered light lists ",k," MAE ",diff);
        require(diff<.008,"Lost lights under jitter");
    }
    // Two independent rigid motions separated by a static interval, followed by
    // a stationary frame. This also checks a previously populated SSBO at count 0.
    std::ofstream sparse(out/"motion-ranges.csv");
    sparse<<"case,visible,moving,mean_px,max_px,max_depth_m,peak_motion_px,rejected,mean_weight,age\n";
    s=studioPair();s.chooseAA(2);
    require(s.models.size()>=3,"Motion range fixture");
    std::swap(s.models[1],s.models[2]);s.models[2].scale.x*=-1.f;
    r.temporal.invalidate();render();
    prior=transforms(s);
    s.models[0].position.z+=.08f;s.models[2].rotation.y-=9.f;
    render();
    const auto& ranges=r.temporal.motions;
    require(ranges.size()==2&&ranges[0].range.y+1<ranges[1].range.x,"Missing sparse rigid intervals");
    checkReprojection(r,"separated",s.camera,prior,sparse,true);
    render();
    require(ranges.empty(),"Old rigid intervals survived a stationary frame");
    checkReprojection(r,"stopped",s.camera,transforms(s),sparse,false);
    s.chooseAA(1);render();
    require(!r.temporal.motionBuffer.id,"Disabled temporal path retained its motion buffer");
    sparse.flush();require(sparse.good(),"Sparse motion report write");
    log.flush();require(log.good(),"Motion report write");
    checkGL("Temporal tests");
    info("PASS temporal tests");
}
} // namespace atria
