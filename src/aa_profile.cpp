#include "effect_tests.hpp"
#include "experiment.hpp"
namespace atria {
// The reference averages 16 independent post-processed RGB samples in display
// space, with an unmodified pixel footprint. It is a comparison, not ground truth.
vector<uint8_t> referenceAA(Renderer& r,Settings s,int w,int h) {
    s.chooseAA(0);
    vector<Uint> sum(size_t(w)*h*4);
    for(int y=0;y<4;++y)for(int x=0;x<4;++x){
        s.camera.jitter=(vec2(x,y)+.5f-2.f)/(4.f*vec2(w,h));
        r.render(s,w,h,true);
        auto frame=readPixels(r.targets.output);
        for(size_t i=0;i<sum.size();i++)sum[i]+=frame[i];
    }
    vector<uint8_t> out(sum.size());
    for(size_t i=0;i<sum.size();i++)out[i]=uint8_t((sum[i]+8)/16);
    return out;
}
void profileAA(Renderer& r,const fs::path& out,Settings s,int w,int h,int repeats){
    require(s.viewMode==0&&s.inspect==Inspect::Final&&repeats>=8,"Use the final image and at least eight samples");
    require(w<=2560&&h<=1440,"AA comparison includes 4x MSAA, use up to 2560x1440");
    constexpr const char* names[]={"none","fxaa","taa","msaa"};
    constexpr int warmup=16;
    std::ofstream csv(out/"aa.csv"),raw(out/"aa-samples.csv");
    csv<<"scene,width,height,path,lights,aa,track,frames,cpu_ms,gpu_ms,gpu_p95_ms,post_ms,mae,rmse,over8_pct,frame_delta\n";
    raw<<"aa,track,index,cpu_ms,gpu_ms,depth_ms,post_ms\n";
    csv<<std::setprecision(9);raw<<std::setprecision(9);
    Camera base=s.camera;
    vec3 right=glm::normalize(glm::cross(base.look-base.eye,base.up));
    auto reference=referenceAA(r,s,w,h);
    savePng(out/"reference.png",w,h,reference);
    for(int pass=0;pass<2;++pass)for(int k=0;k<4;++k){
        // Reverse method order for motion. Both tracks end at the same pose.
        int method=pass?3-k:k;
        s.chooseAA(method);
        string label=pass?"moving":"static";
        r.temporal.invalidate();
        vector<Record> data;
        vector<uint8_t> last;
        double variation=0;
        for(int i=-warmup;i<repeats;++i){
            float offset=pass?.42f*std::sin(float(i+1-repeats)*.026f):0.f;
            s.camera=base;
            s.camera.eye+=right*offset;s.camera.look+=right*(offset*.55f);
            r.render(s,w,h,true);
            if(i<0)continue;
            data.push_back({r.cpuSubmitMs,r.timer.latest});
            raw<<names[method]<<','<<label<<','<<i<<','<<r.cpuSubmitMs<<','<<r.timer.latest.total()<<','
               <<r.timer.latest.ms[1]<<','<<r.timer.latest.ms[5]<<'\n';
            auto current=readPixels(r.targets.output);
            if(!last.empty())variation+=errorRGB(last,current);
            last=std::move(current);
        }
        double sq=0,mae=errorRGB(last,reference);
        size_t over=0;
        for(size_t i=0;i<last.size();i+=4){
            int peak=0;
            for(int j=0;j<3;++j){
                int delta=std::abs(int(last[i+j])-int(reference[i+j]));
                peak=std::max(peak,delta);sq+=double(delta*delta);
            }
            over+=peak>8;
        }
        double rmse=std::sqrt(sq/(double(w)*h*3)),gpu=quantile(data,6,.5);
        savePng(out/(label+"-"+names[method]+".png"),w,h,last);
        csv<<s.name<<','<<w<<','<<h<<','<<pathName(s.path)<<','<<s.lights<<','<<names[method]<<','<<label
           <<','<<repeats<<','<<quantile(data,-1,.5)<<','<<gpu<<','<<quantile(data,6,.95)<<','<<quantile(data,5,.5)
           <<','<<mae<<','<<rmse<<','<<100.*over/(double(w)*h)<<','<<variation/(repeats-1)<<'\n';
        csv.flush();raw.flush();
        info("AA ",label," ",names[method]," | ",gpu," ms | RGB MAE ",mae," RMSE ",rmse," temporal delta ",variation/(repeats-1));
    }
    require(csv.good()&&raw.good(),"Cannot save AA comparison");
    checkGL("AA comparison");info("PASS AA comparison");
}
// Render genuine low/high pairs. The two resolutions have independent raster
// footprints and material derivatives. Supervision integrates four high-res
// subpixel projections; evaluation can use a denser reference independently.
static void trainingPairs(Renderer& r,const fs::path& out,Settings s,int w,int h,int count){
    require(!(w%2||h%2)&&w<=2560&&h<=1440,"Even target, up to 2560x1440");
    const Camera camera=s.camera;
    const vec3 right=glm::normalize(glm::cross(camera.look-camera.eye,camera.up));
    float dist=std::min(9.f,glm::distance(camera.eye,camera.look));
    s.chooseAA(0);
    std::ofstream rows(out/"pairs.csv");
    rows<<"frame,scene,width,height,x,y,z,fov\n";
    for(int i=0;i<count;++i){
        const float a=6.2831853f*float(i)/float(count);
        s.camera=camera;
        float offset=std::sin(a)*.137f*dist;
        s.camera.eye+=right*offset+vec3(0,std::sin(a*2.f)*.044f*dist,0);
        s.camera.look+=right*offset*.35f;
        s.camera.fov=camera.fov*(.97f+.1f*std::sin(3.f*a+.4f));
        s.time=1.25f+float(i)*.035f;
        const string id=std::to_string(10000+i).substr(1);
        r.render(s,w/2,h/2,true);
        savePng(out/(id+"-input.png"),w/2,h/2,readPixels(r.targets.output));
        vector<Uint> sum(size_t(w)*h*4);
        for(float y:{-.25f,.25f})for(float x:{-.25f,.25f}){
            s.camera.jitter=vec2(x/w,y/h);r.render(s,w,h,true);
            auto hi=readPixels(r.targets.output);
            for(size_t j=0;j<hi.size();++j)sum[j]+=hi[j];
        }
        vector<uint8_t> target(sum.size());
        for(size_t j=0;j<sum.size();++j)target[j]=uint8_t((sum[j]+2)/4);
        savePng(out/(id+"-target.png"),w,h,target);
        rows<<i<<','<<s.name<<','<<w<<','<<h<<','<<s.camera.eye.x<<','<<s.camera.eye.y<<','<<s.camera.eye.z<<','<<s.camera.fov<<'\n';
        if((i+1)%8==0)info("Paired renders ",i+1," / ",count);
    }
    rows.flush();require(rows.good(),"Cannot write pair manifest");
    info("PASS ",count," native 2x training pairs");
}
void motionLab(Renderer& r,const fs::path& out,Settings s,int w,int h,int count,bool train,bool frames){
    require(s.viewMode==0&&s.inspect==Inspect::Final,"Use the final view");
    if(train){trainingPairs(r,out,s,w,h,count);return;}
    require(w<=2560&&h<=1440&&count>=12&&count<=96&&size_t(w)*h*count<=85000000,
            "Use 12 to 96 frames at up to 2560x1440 (85 million pixels total)");
    Camera base=s.camera;
    const vec3 right=glm::normalize(glm::cross(base.look-base.eye,base.up));
    const int hold=std::min(8,count/3),stop=count-hold,turn=stop/2;
    // Same trajectory, phase order and projection for every method. The
    // final hold reuses a single reference. Generate the references up front
    // so that supersampling never touches a measured history.
    auto pose=[&](int i){
        s.camera=base;
        int step=std::clamp(i+1,0,stop);
        float offset=.01092f*(step<=turn?step:turn-1.75f*(step-turn));
        s.camera.eye+=right*offset;s.camera.look+=right*(.55f*offset);
    };
    vector<vector<uint8_t>> reference;
    for(int i=-1;i<stop;++i){
        pose(i);reference.push_back(referenceAA(r,s,w,h));
    }
    savePng(out/"turn-reference.png",w,h,reference[turn]);
    savePng(out/"stop-reference.png",w,h,reference[stop]);
    std::ofstream csv(out/"motion-track.csv"),totals(out/"motion-summary.csv");
    csv<<"scene,method,frame,track,mae,rmse,temporal_residual,changed_pixels,changed_mae,over8_pct,gpu_ms,post_ms,history_age,pan_px,jitter_x,jitter_y\n"<<std::setprecision(10);
    totals<<"scene,method,width,height,frames,track,mae,rmse,temporal_residual,over8_pct,gpu_ms,p95_ms\n"<<std::setprecision(10);
    for(const auto& label:{string("legacy"),string("fxaa"),string("adaptive")}){
        std::ofstream stream,truth;
        if(frames){
            stream.open(out/(label+".rgba"),std::ios::binary);
            if(label=="legacy")truth.open(out/"reference.rgba",std::ios::binary);
        }
        const bool temporal=label!="fxaa";
        s.chooseAA(temporal?2:1);s.resolve=label=="adaptive";r.temporal.invalidate();
        vector<uint8_t> previous;
        vector<Record> data;
        double maeSum=0,rmseSum=0,residualSum=0,overSum=0;
        for(int i=-16;i<count;++i){
            pose(i);r.render(s,w,h,true);
            if(i<-1)continue;
            auto frame=readPixels(r.targets.output);
            if(i<0){previous=std::move(frame);continue;}
            const auto& ref=reference[std::min(i+1,stop)];
            const auto& prior=reference[std::min(i,stop)];
            if(frames){
                // Same bottom-up RGBA8 convention as --tour-frames.
                stream.write(reinterpret_cast<const char*>(frame.data()),std::streamsize(frame.size()));
                if(label=="legacy")truth.write(reinterpret_cast<const char*>(ref.data()),std::streamsize(ref.size()));
            }
            double sum=0,sq=0,residual=0,changedError=0;
            size_t changed=0,over=0;
            for(size_t k=0;k<frame.size();k+=4){
                int peak=0,delta=0,error=0;
                for(int c=0;c<3;++c){
                    int d=int(frame[k+c])-ref[k+c];
                    int movement=int(ref[k+c])-prior[k+c];
                    peak=std::max(peak,std::abs(d));delta=std::max(delta,std::abs(movement));
                    error+=std::abs(d);sq+=d*d;
                    residual+=std::abs(int(frame[k+c])-previous[k+c]-movement);
                }
                over+=peak>8;sum+=error;
                if(delta>8){++changed;changedError+=error;}
            }
            const double pixels=double(w)*h;
            const double mae=sum/(pixels*3),rmse=std::sqrt(sq/(pixels*3)),miss=over*100./pixels;
            residual/=pixels*3;
            require(std::isfinite(mae+rmse+residual)&&(!temporal||r.temporal.age==17+i),"Broken motion track");
            const string track=i>=stop?"hold":i>=turn?"reverse":"pan";
            csv<<s.name<<','<<label<<','<<i<<','<<track<<','<<mae<<','<<rmse<<','<<residual<<','<<changed<<','
               <<changedError/(3.*std::max(size_t(1),changed))<<','<<miss<<','<<r.timer.latest.total()<<','
               <<r.timer.latest.ms[5]<<','<<r.temporal.age<<','<<(temporal?r.temporal.cameraSpeed:0.f)<<','
               <<r.frameCamera.jitter.x*w<<','<<r.frameCamera.jitter.y*h<<'\n';
            data.push_back({r.cpuSubmitMs,r.timer.latest});
            maeSum+=mae;rmseSum+=rmse;overSum+=miss;residualSum+=residual;
            if(i+1==turn||i+1==stop||i+1==count){
                const auto n=data.size();
                totals<<s.name<<','<<label<<','<<w<<','<<h<<','<<n<<','<<track<<','<<maeSum/n<<','<<rmseSum/n
                      <<','<<residualSum/n<<','<<overSum/n<<','<<quantile(data,6,.5)<<','<<quantile(data,6,.95)<<'\n';
                info(label," ",track," | ",n," frames | MAE ",maeSum/n," | temporal residual ",residualSum/n);
                auto key=i+1==turn?"turn":i+1==stop?"stop":"settled";
                savePng(out/(string(key)+"-"+label+".png"),w,h,frame);
                data.clear();maeSum=rmseSum=residualSum=overSum=0;
            }
            previous=std::move(frame);
        }
        if(frames){
            stream.flush();require(stream.good(),"Motion stream write failed");
            if(label=="legacy"){truth.flush();require(truth.good(),"Reference stream write failed");}
        }
    }
    csv.flush();totals.flush();
    require(csv.good()&&totals.good(),"Failed to save motion data");
    checkGL("Temporal comparison");info("PASS reference-relative motion, reversal and settling");
}
} // namespace atria
