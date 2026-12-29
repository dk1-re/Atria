#include "effect_tests.hpp"
#include "experiment.hpp"
#include "msaa_read.hpp"
namespace atria {
namespace {
struct Frame {
    Picture image;
    vector<Uint> owners,z;
    vector<Pixel4> ms;
    vector<vec4> velocity;
    int glass=0;
};
Frame readFrame(const Renderer& r,const Settings& s,SampleReader& reader){
    Frame x;x.image=capture(r);x.glass=r.glassDraws;
    const int w=r.targets.w,h=r.targets.h;
    if(s.samples==4)x.ms=reader.read(r,s);
    else {
        x.owners=download<Uint>(r.targets.owner.color,w,h,GL_RED_INTEGER,GL_UNSIGNED_INT);
        x.z=download<Uint>(r.targets.hdr.depth,w,h,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8);
        if(s.useTemporal())x.velocity=download<vec4>(r.temporal.velocity,w,h);
    }
    return x;
}
Visibility audit(const Renderer& r,const Settings& s,const Frame& reference){
    require(r.stream.active,"GPU submission unexpectedly inactive");
    const auto& stream=r.stream;
    vector<Uint> flags;
    auto report=stream.inspect(&flags);
    require(report.candidates==report.emitted+report.occluded+report.culled,"Candidate accounting");
    if(s.submission==Submission::Indirect)require(!report.occluded,"MDI applied extra occlusion");
    vector<uint8_t> winner(r.triangles+1);
    auto mark=[&](Uint token){require(token<winner.size(),"Corrupt CPU primitive token");winner[token]=1;};
    for(auto v:reference.owners)mark(v);
    for(const auto& px:reference.ms)for(auto lane:px)mark(lane.owner);
    size_t n=report.candidates;
    if(!n){
        require(!r.depthDraws&&!r.opaqueDraws&&!stream.commands.id,"Draw attempted on an empty scene");
        return report;
    }
    vector<DrawCommand> commands(n*2);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(stream.commands,0,GLsizeiptr(commands.size()*sizeof(DrawCommand)),commands.data());
    vector<bool> assigned(n,false);
    for(size_t i=0;i<n;++i){
        const auto& packet=stream.records[i];auto m=packet.draw;
        require(m.w<n&&!assigned[m.w],"Color command collision");
        assigned[m.w]=true;
        bool visible=Frustum(r.vp*packet.world).sees(Box{vec3(packet.low),vec3(packet.high)});
        require(visible==(flags[i]!=0),"GPU and host frusta disagree for batch "+std::to_string(i));
        auto check=[&](DrawCommand cmd,bool enabled){
            require(cmd.count==m.x&&cmd.first==m.y&&cmd.baseVertex==0&&cmd.baseInstance==i&&
                    cmd.instances==Uint(enabled),"Bad indirect command");
        };
        check(commands[i],visible);check(commands[n+m.w],flags[i]==1);
        const size_t end=size_t(m.z)+m.x/3;
        require(m.z>0&&end<=winner.size(),"Primitive range outside mesh");
        if(flags[i]!=1)for(size_t id=m.z;id<end;++id)
            if(winner[id])throw std::runtime_error("Rejected a visible primitive "+std::to_string(id));
    }
    require(stream.prepass.size()==size_t(r.depthDraws)&&stream.shading.size()==size_t(r.opaqueDraws),"Submission counters");
    return report;
}
void saveColorDifferences(const fs::path& out,int w,int h,const Frame& ref,const Frame& candidate){
    savePng(out/"failed-reference.png",w,h,ref.image.rgb);
    savePng(out/"failed-candidate.png",w,h,candidate.image.rgb);
    std::ofstream file(out/"failed-colors.csv");
    file<<"x,y_gl,y_png,owner,ref_r,ref_g,ref_b,r,g,b,ref_hdr_r,ref_hdr_g,ref_hdr_b,hdr_r,hdr_g,hdr_b\n";
    file<<std::setprecision(9);
    for(size_t i=0;i<ref.owners.size();++i){
        bool same=true;
        for(int k=0;k<3;k++){
            size_t j=4*i+k;
            same&=ref.image.rgb[j]==candidate.image.rgb[j]&&ref.image.hdr[j]==candidate.image.hdr[j];
        }
        if(same)continue;
        file<<i%w<<','<<i/w<<','<<h-1-i/w<<','<<ref.owners[i];
        for(auto* frame:{&ref,&candidate})for(int k=0;k<3;k++)file<<','<<int(frame->image.rgb[4*i+k]);
        for(auto* frame:{&ref,&candidate})for(int k=0;k<3;k++)file<<','<<frame->image.hdr[4*i+k];
        file<<'\n';
    }
}
void checkSamples(const Frame& a,const Frame& b,const fs::path& out,int w,int h,const Settings& s,const string& name){
    require(a.owners==b.owners&&a.z==b.z,"Depth or primitive ID mismatch");
    require(a.velocity.size()==b.velocity.size(),"Motion target size mismatch");
    if(a.velocity!=b.velocity){
        size_t changed=0;
        for(size_t i=0;i<a.velocity.size();++i){
            auto x=a.velocity[i],y=b.velocity[i];
            if(x==y)continue;
            if(changed<6){
                auto print=[](vec4 v){
                    std::ostringstream out;
                    out<<std::setprecision(8)<<v.x<<','<<v.y<<','<<v.z<<','<<v.w;
                    return out.str();
                };
                info("Motion diff | sample ",i," owner ",a.owners.at(i)," z ",a.z.at(i)>>8,
                  " reference [",print(x),"] candidate [",print(y),"]");
            }
            ++changed;
        }
        require(!changed,"Temporal vector mismatch at "+std::to_string(changed)+" samples");
    }
    require(a.glass==b.glass,"Transparent queue mismatch");
    require(a.ms.size()==b.ms.size(),"Sampling mode mismatch");
    for(size_t i=0;i<a.ms.size();++i)for(int j=0;j<4;++j){
        const auto& x=a.ms[i][j];const auto& y=b.ms[i][j];
        if(!x.surfaceEquals(y)||!x.colorEquals(y)){
            const char* mode=submissionTags[int(s.submission)];
            info(name," ",mode," at pixel ",i%w,",",i/w," lane ",j," owners ",x.owner,",",y.owner);
            saveSampleDifferences(out,w,h,"submission",name,mode,s,b.ms,a.ms);
            throw std::runtime_error(x.surfaceEquals(y)?"Per-sample HDR mismatch":"Per-sample surface mismatch");
        }
    }
}
// Use one immutable direct reference per camera. Replaying the CPU path as
// well catches a changing source image even when the indirect path is stable.
void repeatEdges(Renderer& r,const fs::path& out,SampleReader& reader,int rounds) {
    std::ofstream log(out/"edge-runs.csv"),positions(out/"sample-positions.csv");
    positions<<"case,lane,x,y\n"<<std::setprecision(9);
    log<<"case,run,mode,width,height,all_lights,locations,changed_pixels,rgb_peak,hdr_peak\n";
    auto compareScene=[&](Settings scene,const string& label,int w,int h,bool alternate){
        scene.path=RenderPath::Deferred;scene.chooseAA(3);scene.submission=Submission::Cpu;
        r.render(scene,w,h,true);
        const auto reference=readFrame(r,scene,reader);
        require(reference.ms.size()==size_t(w)*h,"Missing edge replay reference");
        for(int lane=0;lane<4;++lane){
            vec2 xy=r.targets.sampleXY[lane];
            positions<<label<<','<<lane<<','<<xy.x<<','<<xy.y<<'\n';
        }
        savePng(out/("edge-"+label+".png"),w,h,reference.image.rgb);
        for(int i=0;i<rounds;++i)for(int k=0;k<3;++k){
            scene.submission=Submission(k);
            scene.resolveAll=alternate&&(3*i+k)%2;
            r.render(scene,w,h,true);
            auto current=readFrame(r,scene,reader);
            auto d=compare(reference.image,current.image);
            if(k)audit(r,scene,reference);
            log<<label<<','<<i<<','<<submissionTags[k]<<','<<w<<','<<h<<','<<int(scene.resolveAll)
               <<','<<current.ms.size()*4<<','<<d.changed<<','<<d.peak<<','<<d.hdr<<std::endl;
            checkSamples(reference,current,out,w,h,scene,label);
            require(exactEnough(d),"Edge replay pixel mismatch in "+label);
        }
        info("PASS ",rounds," edge replays of ",label," on CPU, MDI and Hi-Z");
    };
    if(fs::is_regular_file(root/"assets"/"Sponza"/"Sponza.gltf")){
        Settings day;day.select(0,loadGallery(root/"scenes"/"day.json").scenes.at(0));
        day.packed=true;
        compareScene(day,"day",387,219,false);
        Settings night;night.select(0,loadGallery(root/"scenes"/"night.json").scenes.at(0));
        night.packed=false;night.rate=MsaaLighting::Full;night.pruning=Pruning::Compact;
        night.lights=512;night.time=1.25f;night.markers=false;
        compareScene(night,"night",389,223,true);
    }else compareScene(studioPair(),"studio",387,219,false);
    log.flush();positions.flush();require(log.good()&&positions.good(),"Could not save edge replays");
}
}
void checkSubmission(Renderer& r,const fs::path& out,int w,int h,int motionRuns,int edgeRuns){
    SampleReader reader;
    std::ofstream results(out/"gpu-check.csv");
    results<<"case,path,samples,frame,mode,candidates,frustum,occluded,retained,triangles,depth_calls,color_calls,glass_calls,checked_samples,changed_pixels,rgb_peak,hdr_peak\n";
    size_t comparisons=0,samples=0,occluded=0;
    std::ofstream replay;
    if(motionRuns>1){
        replay.open(out/"motion-runs.csv");
        replay<<"run,frame,mode,locations,different_vectors,changed_pixels,rgb_peak,hdr_peak\n";
    }
    auto run=[&](const string& label,Settings s,int count=1,int round=0){
        vector<Frame> cpu;
        info("GPU audit ",label," | ",pathName(s.path)," ",s.samples,"x | frames ",count);
        auto eye=s.camera.eye;
        for(auto mode:{Submission::Cpu,Submission::Indirect,Submission::HiZ}){
            s.submission=mode;r.temporal.invalidate();
            for(int i=0;i<count;++i){
                if(count>1){
                    s.camera.eye=eye+vec3(.018f,0,.026f)*float(i);
                    s.time=1.25f+.016f*i;
                }
                r.render(s,w,h,true);
                auto image=readFrame(r,s,reader);
                if(mode==Submission::Cpu){
                    require(!r.stream.active&&!r.stream.commands.id,"GPU stream survived CPU fallback");
                    cpu.push_back(std::move(image));continue;
                }
                const Frame& ref=cpu.at(i);
                auto report=audit(r,s,ref);
                auto delta=compare(ref.image,image.image);
                const size_t checked=size_t(w)*h*s.samples;
                if(motionRuns>1&&label=="motion"){
                    require(ref.velocity.size()==checked&&image.velocity.size()==checked,"Incomplete motion targets");
                    size_t different=0;
                    for(size_t k=0;k<checked;++k)different+=ref.velocity[k]!=image.velocity[k];
                    replay<<round<<','<<i<<','<<submissionTags[int(mode)]<<','<<checked<<','<<different<<','
                          <<delta.changed<<','<<delta.peak<<','<<delta.hdr<<std::endl;
                    if(different||!exactEnough(delta))info("Motion audit run ",round," frame ",i," ",submissionTags[int(mode)]);
                }
                if(!round)results<<label<<','<<pathName(s.path)<<','<<s.samples<<','<<i<<','<<submissionTags[int(mode)]
                       <<','<<report.candidates<<','<<report.culled<<','<<report.occluded<<','<<report.emitted
                       <<','<<report.submittedTriangles<<','<<r.depthDraws<<','<<r.opaqueDraws<<','<<image.glass
                       <<','<<checked<<','<<delta.changed<<','<<delta.peak<<','<<delta.hdr<<std::endl;
                checkSamples(ref,image,out,w,h,s,label);
                if(!exactEnough(delta)){
                    if(s.samples==1)saveColorDifferences(out,w,h,ref,image);
                    info("Colour mismatch ",label," ",submissionTags[int(mode)]," frame ",i," RGB peak ",delta.peak," HDR ",delta.hdr);
                    throw std::runtime_error("Final or HDR image mismatch for "+label);
                }
                if(round)continue; // Optional repetitions have a separate, fixed-schema report.
                comparisons++;samples+=checked;occluded+=report.occluded;
                if(label=="street"){
                    require(report.candidates==953&&report.culled>100&&report.emitted>50&&
                            r.depthDraws==2&&r.opaqueDraws==2,"Harbor fixture lost batching");
                    if(mode==Submission::HiZ)require(report.occluded>50,"Occlusion test has no meaningful effect");
                }
            }
        }
    };
    Settings city;city.select(0,loadGallery(root/"scenes"/"harbor.json").scenes[0]);
    city.path=RenderPath::Deferred;city.packed=true;city.chooseAA(0);run("street",city);
    auto draws=r.stream.rebuilds,uploads=r.stream.uploads;
    city.submission=Submission::HiZ;city.camera.eye.z-=.34f;
    r.render(city,w,h,true);
    require(r.stream.rebuilds==draws&&r.stream.uploads==uploads,"Unchanged packets were reuploaded");
    city.models[0].tint.r+=.2f;city.models[1].position.z+=.1f;
    r.render(city,w,h,true);
    require(r.stream.rebuilds==draws&&r.stream.uploads==uploads+1,"Pose edit rebuilt draw groups");
    city.models[4].scale.z*=-1;city.models[5].visible=false;
    r.render(city,w,h,true);
    require(r.stream.rebuilds==draws+1&&r.stream.records.size()==952,"Topology edit ignored");
    city.setSamples(4);run("street-msaa",city);
    city.camera.eye={.1f,1.65f,4.15f};city.camera.look={-7.f,2.5f,2.f};
    city.setSamples(1);run("cross-street",city);
    city.camera.eye={3.1f,.42f,2.98f};city.camera.look={-4,2.5f,-3};
    city.camera.nearClip=.35f;run("near-clip",city);
    city.camera.eye={1,18,19};city.camera.look={1,24,23};run("skyline",city);
    for(auto& obj:city.models)obj.visible=false;
    r.render(city,w,h,true);
    require(r.stream.active&&r.stream.records.empty()&&!r.stream.packets.id,"Empty scene retained packets");
    run("empty",city);
    auto pair=studioPair();pair.chooseAA(0);pair.models[1].scale.x*=-1.f;
    for(auto path:{RenderPath::Forward,RenderPath::Tiled,RenderPath::Clustered,RenderPath::Deferred}){
        pair.path=path;
        for(int n:{1,4}){
            pair.setSamples(n);pair.pruning=Pruning::Compact;run("glass",pair);
            require(r.glassDraws>=2,"Glass fixture lost transparency");
            if(path==RenderPath::Clustered||path==RenderPath::Deferred){
                pair.pruning=Pruning::Visible;pair.packed=false;run("bounds",pair);
                pair.pruning=Pruning::Box;run("classic",pair);pair.packed=true;
            }
        }
    }
    pair.setSamples(1);pair.lightMode(SunFilter::Soft,true);
    pair.models[0].spin={0,21,0};pair.chooseAA(2);
    for(int repeat=0;repeat<motionRuns;++repeat)run("motion",pair,9,repeat);
    if(motionRuns>1){
        replay.flush();require(replay.good(),"Could not save motion replay");
        info("PASS ",motionRuns," camera and rigid motion replays of 9 frames, both GPU paths");
    }
    auto tie=studioPair();tie.models.resize(3);
    tie.models[1]=tie.models[0];tie.models[1].tint=vec3(.1f,.2f,1.f);
    tie.models[1].name="Coplanar";tie.chooseAA(3);run("depth-tie",tie);
    Settings gallery;gallery.select(0,loadGallery(root/"scenes"/"aurora.json").scenes[0]);
    gallery.packed=true;gallery.chooseAA(2);gallery.chooseReflections(Reflections::Hybrid);
    gallery.lightMode(SunFilter::Soft,true);run("combined",gallery,4);
    if(fs::is_regular_file(root/"assets"/"Sponza"/"Sponza.gltf")){
        Settings day;day.select(0,loadGallery(root/"scenes"/"day.json").scenes[0]);
        day.path=RenderPath::Deferred;day.packed=true;day.chooseAA(2);
        // Do not reset the indirect stream between galleries. A CPU pass
        // between cases would conceal stale command/packet binding ranges.
        auto transition=[&](Settings scene){
            scene.submission=Submission::Indirect;r.temporal.invalidate();
            r.render(scene,w,h,true);
            auto pixels=readFrame(r,scene,reader);
            audit(r,scene,pixels);
            checkGL("Stream transition");
            return pixels;
        };
        auto switched=transition(day);
        transition(gallery);transition(city);transition(day);
        info("PASS direct GPU topology transitions, including 44 to 103 candidates");
        for(auto& obj:city.models)obj.visible=true;
        transition(city);auto repeated=transition(day);
        checkSamples(switched,repeated,out,w,h,day,"topology");
        require(exactEnough(compare(switched.image,repeated.image)),"Indirect stream changed after switching scenes");
        day.chooseAA(0);run("cutout",day);
        day.chooseAA(3);run("cutout-msaa",day);
    }
    if(edgeRuns)repeatEdges(r,out,reader,edgeRuns);
    results.flush();require(results.good(),"Could not save GPU audit");
    checkGL("GPU audit");
    info("GPU audit | ",comparisons," comparisons | ",samples," samples | ",occluded," occluded batches | no lost winners");
}
} // namespace atria
