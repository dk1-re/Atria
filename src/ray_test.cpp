#include "effect_tests.hpp"
#include "experiment.hpp"
namespace atria {
namespace {
using Features=std::array<float,16>;
vector<Features> descriptors(const RayEffect& a){
    vector<Features> data(size_t(a.gridX)*a.gridY);
    require(a.captureFeatures&&data.size()*sizeof(Features)<=a.featureBytes,"Ray feature capture not enabled");
    glGetNamedBufferSubData(a.features,0,GLsizeiptr(data.size()*sizeof(Features)),data.data());
    checkGL("Visibility feature download");return data;
}
void maskPng(const fs::path& file,const RayEffect& a,const vector<vec4>& pixels,const vector<vec4>& guide,int channel){
    vector<uint8_t> image(pixels.size()*4,255);
    for(size_t k=0;k<pixels.size();++k){
        float v=std::clamp(pixels[k][channel],0.f,1.f);
        for(int i=0;i<3;++i)image[k*4+i]=guide[k].w>0?uint8_t(255*v+.5f):uint8_t(11+i*4);
    }
    savePng(file,a.gridX,a.gridY,image);
}
struct Quality {
    double mae=0,mse=0,penumbra=0;
    size_t valid=0,partial=0;
    double psnr() const{return -10.*std::log10(std::max(1.e-12,mse));}
};
Quality compareVisibility(const vector<vec4>& map,const vector<vec4>& reference,const vector<vec4>& guide,int channel=1){
    Quality q;
    require(map.size()==reference.size()&&map.size()==guide.size(),"Incorrect visibility extents");
    for(size_t k=0;k<map.size();++k){
        if(guide[k].w<=0)continue;
        double v=map[k][channel],target=reference[k].x;
        require(v>=0&&v<=1&&target>=0&&target<=1,"Out of range visibility");
        double d=std::abs(v-target);
        q.mae+=d;q.mse+=d*d;++q.valid;
        if(target>0&&target<1){q.penumbra+=d;++q.partial;}
    }
    require(q.valid>0,"No receivers in ray test");
    q.mae/=q.valid;q.mse/=q.valid;q.penumbra/=std::max(size_t(1),q.partial);
    return q;
}
void pairs(Renderer& r,const fs::path& out,Settings s,int w,int h,int count,int refs,bool steady){
    require(w<=960&&h<=540&&count<=240,"Keep each visibility capture under 960x540 and 240 pairs");
    r.rays.captureFeatures=true;
    s.rt=3;s.rtSamples=1;
    const Camera camera=s.camera;
    const vec3 side=glm::normalize(glm::cross(camera.look-camera.eye,camera.up));
    const float radius=std::min(7.f,glm::distance(camera.eye,camera.look));
    std::ofstream csv(out/"rays.csv");
    csv<<"frame,scene,width,height,history,angle,valid,partial,refs,filename\n";
    std::mt19937 rng(steady?73631:19235);
    constexpr int holds[]={12,18,26,9,36,20,14,24,16,32,10,28};
    constexpr int history[]={1,2,5,9,4,16,1,8,3,12,1,6};
    for(int i=0;i<count;i++){
        auto& a=r.rays;
        a.invalidate();a.seed=(steady?1429:37)+47*i;
        float phase=glm::two_pi<float>()*float(i)/count+(steady?.317f:0.f);
        s.rtAngle=.55f+float(rng()%1350)*.01f;
        s.sunTurn=32*std::sin(phase*2.f+.2f);
        s.time=.37f+float(i)*.09f;
        int steps=steady?holds[i%12]:history[i%12];
        const float target=radius*.149f*std::sin(phase);
        for(int j=1;j<=steps;++j){
            s.camera=camera;
            float offset=target+(steady||i%3==1?0.f:(j-steps)*.0015f*radius);
            s.camera.eye+=side*offset+vec3(0,.053f*radius*std::sin(phase*3.f),0);
            s.camera.look+=side*offset*.3f;
            s.camera.fov*=.97f+.127f*std::cos(phase*2.f);
            r.render(s,w,h,true);
        }
        auto input=descriptors(a);
        auto signal=download<vec4>(a.estimate[a.read],a.gridX,a.gridY);
        auto guide=download<vec4>(a.guide[a.read],a.gridX,a.gridY);
        // Generate the clean target only after all noisy inputs have been read.
        auto ref=r.referenceShadow(s,refs);
        auto quality=compareVisibility(signal,ref,guide,0);
        string id=std::to_string(10000+i).substr(1);
        vector<std::array<float,18>> rows;rows.reserve(quality.valid);
        for(size_t j=0;j<input.size();++j){
            if(guide[j].w<=0)continue;
            std::array<float,18> row{};
            std::copy(input[j].begin(),input[j].end(),row.begin());
            row[16]=ref[j].x;row[17]=signal[j].x;
            for(float v:row)require(std::isfinite(v),"Invalid ray feature");
            require(row[0]==row[17],"Incorrect descriptor order");
            rows.push_back(row);
        }
        const string filename=id+".f32";
        std::ofstream file(out/filename,std::ios::binary);
        file.write(reinterpret_cast<const char*>(rows.data()),std::streamsize(rows.size()*sizeof(rows[0])));
        file.flush();require(file.good(),"Cannot write visibility pairs");
        if(i==0||i==count/2||i==count-1){
            maskPng(out/(id+"-noisy.png"),a,signal,guide,0);
            maskPng(out/(id+"-target.png"),a,ref,guide,0);
        }
        csv<<i<<','<<s.name<<','<<a.gridX<<','<<a.gridY<<','<<steps<<','<<s.rtAngle<<','<<quality.valid<<','
           <<quality.partial<<','<<refs<<','<<filename<<std::endl;
        if(i%4==0)info("Shadow pairs ",s.name," ",i+1," / ",count," | ",quality.partial," soft boundary pixels");
    }
    require(csv.good(),"Cannot write visibility manifest");info("PASS native visibility pairs ",count);
}
struct alignas(16) QueryRay {vec4 p,d;};
void verifyTraversal(Renderer& r,const Settings& s,std::ofstream& csv,const string& label){
    auto& world=r.rays.world;
    auto& program=r.pipe.traceQuery;
    vector<QueryRay> rays;
    std::mt19937 rng(30739);
    auto unit=[&]{return float(rng()%65536)/65535.f;};
    auto right=glm::normalize(glm::cross(s.camera.look-s.camera.eye,s.camera.up));
    auto front=glm::normalize(s.camera.look-s.camera.eye),up=glm::cross(right,front);
    // A mix of camera, secondary, finite-length and axis-parallel rays. Aim
    // some rays at actual leaf triangles using non-uniform world transforms.
    for(int i=0;i<96;++i){
        vec3 d=glm::normalize(front+right*(unit()*1.9f-.95f)+up*(unit()*1.1f-.55f));
        rays.push_back({vec4(s.camera.eye,i%7==2?.064f:128.f),vec4(d,0)});
        vec3 p=s.camera.look+vec3(unit()*4-2,unit()*2-.7f,unit()*4-2);
        rays.push_back({vec4(p,72),vec4(i%3==0?vec3(0,-1,0):i%3==1?vec3(1,0,0):r.sun,0)});
    }
    require(!world.instances.empty(),"No shadow casters for ray fixture");
    for(size_t i=0;i<36;++i){
        const auto& obj=world.instances[i%world.instances.size()];
        auto node=obj.range.x+rng()%(obj.range.y-obj.range.x);
        while(world.bottomNodes[node].low.w<0)++node;
        auto& t=world.triangles[int(world.bottomNodes[node].low.w)];
        glm::mat4 worldMatrix=glm::inverse(obj.inverse);
        vec3 center=vec3(worldMatrix*vec4(vec3(t.p)+(vec3(t.u)+vec3(t.v))*.333333f,1));
        vec3 n=glm::normalize(glm::cross(mat3(worldMatrix)*vec3(t.u),mat3(worldMatrix)*vec3(t.v)));
        rays.push_back({vec4(center+n*.13f,.22f),vec4(-n,0)});
    }
    Buffer queries,hits;
    buffer(queries,rays.size()*sizeof(QueryRay),rays.data());buffer(hits,rays.size()*sizeof(Uint));
    world.bind(program);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,5,queries);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,hits);
    program.set("uCount",int(rays.size()));program.set("uDistanceTest",0);program.use();
    glDispatchCompute(GLuint((rays.size()+63)/64),1,1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    vector<Uint> results(rays.size());glGetNamedBufferSubData(hits,0,GLsizeiptr(results.size()*sizeof(Uint)),results.data());
    program.set("uDistanceTest",1);
    glDispatchCompute(GLuint((rays.size()+63)/64),1,1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    vector<float> distances(rays.size());
    glGetNamedBufferSubData(hits,0,GLsizeiptr(distances.size()*sizeof(float)),distances.data());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,5,0);glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,0);
    r.unbindTrace();
    int count=0,mismatches=0,nearestErrors=0;
    float peakError=0;
    for(size_t j=0;j<rays.size();++j){
        auto& query=rays[j];
        bool expected=world.bruteForce(vec3(query.p),vec3(query.d),query.p.w,Uint(query.d.w));
        mismatches+=results[j]!=Uint(expected);count+=expected;
        float nearest=-1;
        world.bruteForce(vec3(query.p),vec3(query.d),query.p.w,Uint(query.d.w),&nearest);
        float error=std::abs(distances[j]-nearest);
        peakError=std::max(peakError,error);
        nearestErrors+=!std::isfinite(error)||error>.0005f+.00005f*std::abs(nearest);
    }
    csv<<label<<','<<world.ranges.size()<<','<<world.instances.size()<<','<<world.triangles.size()
       <<','<<world.cutouts.size()<<','<<rays.size()<<','<<count<<','<<mismatches<<','<<nearestErrors<<','<<peakError<<std::endl;
    info("BVH ",label," | CPU/GPU mismatches ",mismatches," / ",rays.size()," | hits ",count," | nearest errors ",nearestErrors," peak ",peakError," m");
    require(count>5&&count+5<int(rays.size())&&!mismatches&&!nearestErrors,"Ray queries differ from brute force");
}
void verifyNetwork(Renderer& r,const fs::path& out){
    auto& a=r.rays;
    auto features=descriptors(a);
    auto low=download<vec4>(a.low,a.gridX,a.gridY);
    auto guide=download<vec4>(a.guide[a.read],a.gridX,a.gridY);
    double sum=0;float peak=0;int n=0;
    for(size_t i=0;i<features.size();++i){
        if(guide[i].w<=0)continue;
        auto& x=features[i];
        bool constant=x[6]==x[7]&&(x[6]==0||x[6]==1);
        float residual=a.network.predict(x.data()).x/std::sqrt(std::clamp(16.f*x[8],1.f,16.f));
        float expected=constant?x[6]:std::clamp(.62f*x[1]+.38f*x[3]+residual,0.f,1.f);
        float d=std::abs(expected-low[i].y);
        require(std::isfinite(d)&&low[i].y>=0&&low[i].y<=1,"Non-finite shadow reconstruction");
        sum+=d;peak=std::max(peak,d);n+=!constant;
    }
    info("Shadow network | ",n," nonconstant patches | peak ",peak," mean error ",sum/features.size());
    require(n>32&&peak<.002f,"Visibility CPU/GPU inference mismatch");
    maskPng(out/"neural.png",a,low,guide,1);maskPng(out/"noisy.png",a,low,guide,0);
}
void verifyOutside(Renderer& r,const fs::path& out,int w,int h){
    // An isolated mirror sees the sculpture only through a reflection. The
    // sculpture is outside the frustum and casts no raster or ray shadow.
    auto s=studioPair();
    s.name="MirrorProof";s.models.clear();s.lights=0;s.markers=false;
    s.sun=glm::normalize(vec3(-.42f,1,.66f));s.sunColor=vec3(3.f);
    s.bloom=s.fog=0;s.ssao=false;s.ambient=.65f;s.exposure=0;
    s.camera.eye={0,1.5f,4};s.camera.look={0,-.82f,0};s.camera.fov=27.f;
    Instance floor;floor.source="builtin:polished";floor.name="Mirror";floor.tint=vec3(4.f);
    Instance knot;knot.source="builtin:knot";knot.name="Above";knot.position={0,1.5f,0};
    knot.scale=vec3(.44f);knot.castsShadow=false;knot.tint={7,.5f,.11f};
    s.models={floor,knot};
    s.chooseAA(0);s.chooseRays(0);s.rtStride=1;
    auto frame=[&](Reflections mode,bool visible,const string& name){
        s.chooseReflections(mode);s.models[1].visible=visible;r.render(s,w,h,true);
        auto image=readPixels(r.targets.output);savePng(out/(name+".png"),w,h,image);
        if(visible){
            const auto ids=download<Uint>(r.targets.owner.color,w,h,GL_RED_INTEGER,GL_UNSIGNED_INT);
            for(Uint token:ids)require(token<r.items[1].firstTriangle,"Off-screen fixture visible to the primary camera");
        }
        return image;
    };
    auto ssr=frame(Reflections::Screen,true,"mirror-ssr");
    auto empty=frame(Reflections::Screen,false,"mirror-empty");
    const double ssrChange=errorRGB(ssr,empty);
    auto mirror=frame(Reflections::Traced,true,"mirror-ray");
    size_t offscreen=0,hits=0;
    for(auto v:download<vec4>(r.rays.reflected,w,h)){
        offscreen+=v.w<0;hits+=v.w!=0;
        for(int c=0;c<4;++c)require(std::isfinite(v[c]),"Invalid reflected radiance");
    }
    s.inspect=Inspect::Hits;frame(Reflections::Traced,true,"mirror-hits");s.inspect=Inspect::Final;
    auto baseline=frame(Reflections::Traced,false,"mirror-ray-empty");
    const double change=errorRGB(mirror,baseline);
    std::ofstream report(out/"offscreen.csv");
    report<<"width,height,direct_pixels,reflected_pixels,outside_pixels,ssr_change,ray_change\n"
          <<w<<','<<h<<",0,"<<hits<<','<<offscreen<<','<<ssrChange<<','<<change<<std::endl;
    info("Off-screen sculpture | primary 0 | reflected ",hits," | outside ",offscreen,
         " | SSR change ",ssrChange," | ray change ",change);
    require(report.good()&&offscreen>size_t(w*h/100)&&offscreen==hits&&ssrChange<.01&&change>.1,"Off-screen reflection proof failed");
}
void checks(Renderer& r,const fs::path& out,Settings selected,int w,int h){
    auto& a=r.rays;
    auto s=studioPair();s.chooseAA(0);s.chooseRays(4);s.rtStride=2;s.rtAngle=9;
    a.captureFeatures=true;
    std::ofstream csv(out/"traversal.csv");
    csv<<"case,meshes,instances,triangles,cutout_triangles,rays,hits,mismatches,distance_mismatches,peak_distance_error_m\n";
    auto frame=[&]{r.render(s,w,h,true);};
    for(int i=0;i<9;++i)frame();
    require(a.age==9&&a.world.builds==1&&a.world.updates==1,"Static ray acceleration did not persist");
    require(a.gridX==(w+1)/2&&a.gridY==(h+1)/2,"Incorrect odd ray grid");
    verifyTraversal(r,s,csv,"static");verifyNetwork(r,out);
    auto guide=download<vec4>(a.guide[a.read],a.gridX,a.gridY);
    auto low=download<vec4>(a.low,a.gridX,a.gridY);
    auto ref=r.referenceShadow(s,64);
    auto raw=compareVisibility(low,ref,guide,0),denoised=compareVisibility(low,ref,guide);
    info("Studio visibility ",raw.psnr()," -> ",denoised.psnr()," dB | ",raw.partial," penumbra pixels");
    require(raw.partial>150&&denoised.mse<raw.mse*.62,"Visibility quality regression");
    maskPng(out/"reference.png",a,ref,guide,0);
    s.models[0].position+=vec3(.03f,.12f,-.14f);s.models[0].scale*=vec3(.93f,1.1f,1.05f);
    frame();require(a.world.builds==1&&a.world.updates==2,"Only the TLAS should change for rigid motion");
    verifyTraversal(r,s,csv,"moved");
    auto ids=download<Uint>(r.targets.owner.color,w,h,GL_RED_INTEGER,GL_UNSIGNED_INT);
    auto values=download<vec4>(a.estimate[a.read],a.gridX,a.gridY);
    require(a.motion.size()==1,"Expected one moving receiver");
    int moved=0;
    for(int y=0;y<a.gridY;++y)for(int x=0;x<a.gridX;++x){
        auto token=ids[std::min(h-1,y*2+1)*w+std::min(w-1,x*2+1)];
        auto bounds=a.motion[0].range;
        if(token>=bounds.x&&token<=bounds.y){
            ++moved;
            require(values[y*a.gridX+x].z<=4,"Moving receiver retained stale history");
        }
    }
    require(moved>64,"Missing moving visibility samples");
    s.camera.eye.x+=2.2f;frame();require(a.age==1,"Ray camera cut retained history");
    s.rtStride=3;frame();require(a.age==1&&a.gridX==(w+2)/3,"Ray stride did not reset history");
    s.rtAngle*=.5f;frame();require(a.age==1,"Changing angular radius retained history");
    s.time+=.5f;frame();require(a.age==1,"Ray time seek retained history");
    s.chooseAA(2);s.upscale=3;s.submission=Submission::Indirect;
    frame();frame();require(a.age==2&&r.temporal.age==2&&r.finalSurface().width==w&&r.finalSurface().height==h,
                            "Combined neural reconstruction failed");
    savePng(out/"combined.png",w,h,readPixels(r.finalSurface()));
    s.chooseAA(3);s.upscale=0;frame();require(!a.light.id&&!a.world.top.id,"MSAA retained ray targets");
    selected.chooseRays(1);selected.chooseReflections(Reflections::Traced);selected.rtStride=2;
    r.render(selected,w,h,true);
    if(!a.world.instances.empty())verifyTraversal(r,selected,csv,"gallery");
    verifyOutside(r,out,w,h);
    csv.flush();require(csv.good(),"Cannot write traversal report");
    checkGL("Ray validation");info("PASS ray visibility, neural inference, moving TLAS, history and composition");
}
void track(Renderer& r,const fs::path& out,Settings s,int w,int h,int frames,int refs){
    require(w<=1920&&h<=1080&&frames>=4&&frames<=240,"Use 4..240 frames at up to 1920x1080");
    s.chooseRays(4);s.viewMode=0;
    auto& a=r.rays;
    a.captureFeatures=true;a.seed=2249;
    const Camera base=s.camera;
    const float time=s.time;
    auto side=glm::normalize(glm::cross(base.look-base.eye,base.up));
    const float amount=std::min(1.f,glm::distance(base.eye,base.look)*.11f);
    std::ofstream csv(out/"ray-track.csv");
    csv<<"scene,frame,track,filter,angle,reference_spp,receivers,partial,mae,psnr_db,penumbra_mae,temporal_residual,updated_instances,history_age\n"<<std::setprecision(10);
    vector<vec4> lastGuide,lastRef;
    std::array<vector<float>,5> previous;
    const string labels[]={"raw","spatial","temporal","guided","neural"};
    double first=0,last=0;
    for(int i=0;i<frames;++i){
        const int hold=frames/4;
        const int step=std::min(i,frames-hold-1);
        float f=float(step)/std::max(1,frames-hold-1);
        s.camera=base;
        s.time=time+float(step)/30.f;
        const float offset=std::sin(glm::pi<float>()*f)*amount;
        s.camera.eye+=side*offset;s.camera.look+=side*(offset*.28f);
        r.render(s,w,h,true);
        auto desc=descriptors(a);
        auto guide=download<vec4>(a.guide[a.read],a.gridX,a.gridY);
        auto low=download<vec4>(a.low,a.gridX,a.gridY);
        auto reference=step==i?r.referenceShadow(s,refs):lastRef;
        string id=std::to_string(10000+i).substr(1);
        maskPng(out/(id+"-reference.png"),a,reference,guide,0);
        savePng(out/(id+"-lit.png"),w,h,readPixels(r.targets.output));
        for(int k=0;k<5;++k){
            auto& old=previous[k];old.resize(low.size());
            vector<vec4> view(low.size());
            double delta=0;size_t valid=0;
            for(size_t j=0;j<low.size();++j){
                if(guide[j].w<=0)continue;
                const float unorm=k==4?low[j].y:desc[j][k==0?0:k==1?4:k==2?1:3];
                require(unorm>=-.00001f&&unorm<=1.00001f,"Unstable normalized filter");
                const float v=std::clamp(unorm,0.f,1.f);
                view[j].x=v;
                if(i&&lastGuide[j].w>0){
                    delta+=std::abs((v-old[j])-(reference[j].x-lastRef[j].x));++valid;
                }
                old[j]=v;
            }
            const auto q=compareVisibility(view,reference,guide,0);
            if(k==0)first+=q.mse;
            if(k==4)last+=q.mse;
            maskPng(out/(id+"-"+labels[k]+".png"),a,view,guide,0);
            csv<<s.name<<','<<i<<','<<(i>step?"hold":f<.5f?"pan":"reverse")<<','<<labels[k]<<','
               <<s.rtAngle<<','<<refs<<','<<q.valid<<','<<q.partial<<','<<q.mae<<','<<q.psnr()<<','<<q.penumbra<<',';
            if(valid)csv<<delta/valid;
            csv<<','<<int(a.moved)<<','<<a.age<<'\n';
        }
        lastGuide=std::move(guide);lastRef=std::move(reference);
        if(i%8==0)info("Ray track ",i+1," / ",frames);
    }
    csv.flush();require(csv.good(),"Cannot save visibility track");
    info("Visibility track RMS ",std::sqrt(first/frames)," -> ",std::sqrt(last/frames));
    checkGL("Ray track");info("PASS paired ray motion track");
}
} // namespace
void testRays(Renderer& r,const fs::path& out,Settings s,int w,int h,int frames,int refs,int capture){
    s.chooseAA(0);s.chooseRays(1);s.markers=false;
    if(capture==3){track(r,out,s,w,h,frames,refs);return;}
    if(capture){pairs(r,out,s,w,h,frames,refs,capture==2);return;}
    if(!frames){checks(r,out,s,w,h);return;}
    require(frames>=4&&w<=2560&&h<=1440,"Use four or more ray samples at up to 2560x1440");
    s.rtView=0;s.inspect=Inspect::Final;s.viewMode=0;
    auto& a=r.rays;
    a.collect=true;
    r.render(s,w,h,true);
    auto reference=r.referenceShadow(s,refs);
    auto guide=download<vec4>(a.guide[a.read],a.gridX,a.gridY);
    maskPng(out/"reference.png",a,reference,guide,0);
    std::ofstream scores(out/"ray.csv"),timings(out/"ray-samples.csv");
    scores<<"scene,filter,width,height,grid_width,grid_height,spp,reference_spp,angle,frames,receivers,penumbra,mae,psnr_db,penumbra_mae,first_psnr_db,gpu_ms,p95_ms,trace_ms,filter_ms,upsample_ms,bvh_bytes,instances,triangles\n"<<std::setprecision(10);
    timings<<"filter,index,gpu_ms,trace_ms,filter_ms,upsample_ms\n"<<std::setprecision(10);
    const string name[]={"off","raw","spatial","temporal","neural","guided"};
    vector<vec4> fixed;
    for(int method:{1,2,3,5,4}){
        s.rt=method;a.invalidate();
        vector<Record> data;
        std::array<vector<double>,3> phase;
        double first=0.;
        for(int i=-8;i<frames;++i){
            r.render(s,w,h,true);
            if(i==-8){
                auto cold=download<vec4>(a.low,a.gridX,a.gridY);
                first=compareVisibility(cold,reference,guide).psnr();
                maskPng(out/(name[method]+"-first.png"),a,cold,guide,1);
            }
            if(i<0)continue;
            auto times=a.times();data.push_back({r.cpuSubmitMs,r.timer.latest});
            timings<<name[method]<<','<<i<<','<<r.timer.latest.total();
            for(int k=0;k<3;++k){phase[k].push_back(times[k]);timings<<','<<times[k];}
            timings<<'\n';
        }
        auto low=download<vec4>(a.low,a.gridX,a.gridY);
        if(fixed.empty())fixed=low;
        else for(size_t i=0;i<low.size();++i)require(low[i].x==fixed[i].x,"Denoiser changed its own noisy input");
        auto q=compareVisibility(low,reference,guide);
        maskPng(out/(name[method]+".png"),a,low,guide,1);
        savePng(out/(name[method]+"-lit.png"),w,h,readPixels(r.targets.output));
        scores<<s.name<<','<<name[method]<<','<<w<<','<<h<<','<<a.gridX<<','<<a.gridY<<','<<a.samples<<','<<refs<<','
              <<a.angle<<','<<frames<<','<<q.valid<<','<<q.partial<<','<<q.mae<<','<<q.psnr()<<','<<q.penumbra<<','<<first
              <<','<<quantile(data,6,.5)<<','<<quantile(data,6,.95);
        for(auto& column:phase){
            std::sort(column.begin(),column.end());
            scores<<','<<.5*(column[frames/2]+column[(frames-1)/2]);
        }
        scores<<','<<a.world.bytes<<','<<a.world.instances.size()<<','<<a.world.triangles.size()<<std::endl;
        info(name[method]," | visibility ",q.psnr()," dB | penumbra MAE ",q.penumbra," | GPU ",quantile(data,6,.5)," ms");
    }
    timings.flush();scores.flush();require(scores.good()&&timings.good(),"Cannot write ray benchmark");
    checkGL("Ray benchmark");info("PASS visibility benchmark");
}
} // namespace atria
