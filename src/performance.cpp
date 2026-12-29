#include "renderer.hpp"

namespace atria {
namespace {
size_t textureBytes(const FrameTargets& t){
    auto bytes=[](const Surface& image){return image.color.bytes+image.depth.bytes;};
    size_t sum=t.edgeStencil.bytes;
    for(auto image:{&t.hdr,&t.multi,&t.owner,&t.ao,&t.aoScratch,&t.volume,&t.output})sum+=bytes(*image);
    for(auto& mip:t.pyramid)sum+=bytes(mip);
    for(auto& g:t.buffers)for(auto& tex:g.attributes)sum+=tex.bytes;
    return sum;
}
}
size_t TargetPool::payload()const{return alternate?textureBytes(*alternate):0;}
void TargetPool::acquire(FrameTargets& t,const Budget& b,int w,int h,int samples){
    if(!b.enabled()||samples!=1||config!=b.key){
        alternate.reset();config=b.key;idle=0;
    }else if(t.w!=w||t.h!=h){
        const bool cacheable=t.samples==1&&t.w>0&&t.h>0&&textureBytes(t)<=limit;
        if(alternate&&alternate->w==w&&alternate->h==h){
            std::swap(*alternate,t);++hits;
            if(!cacheable)alternate.reset();
        }else{
            alternate.reset();
            if(cacheable){
                alternate=std::make_unique<FrameTargets>(std::move(t));
                t={};
            }
        }
        idle=0;
    }else if(alternate&&++idle>=lifetime){
        alternate.reset();idle=0;
    }
    t.resize(w,h,samples);
}
void GpuTimer::init() {
    for(auto& set:ring) {
        for(auto& q:set.marks)glGenQueries(1,&q.id);
        glGenQueries(1,&set.localBegin.id);glGenQueries(1,&set.localEnd.id);
        for(auto& q:set.sub)glGenQueries(1,&q.id);
        for(auto& q:set.detail)glGenQueries(1,&q.id);
    }
}
void GpuTimer::resolve(Sample& q) {
    auto read=[](const Query& query){
        GLuint64 stamp=0;glGetQueryObjectui64v(query,GL_QUERY_RESULT,&stamp);
        return stamp;
    };
    // A synchronous request can jump ahead of older asynchronous requests.
    q.pending=false;
    if(q.frame.serial<=latest.frame.serial)return;
    Timings sample;
    sample.frame=q.frame;
    std::array<GLuint64,Timings::stages+1> times{};
    for(size_t i=0;i<times.size();i++){
        times[i]=read(q.marks[i]);
        if(i){
            times[i]=std::max(times[i],times[i-1]);
            sample.ms[i-1]=double(times[i]-times[i-1])*1.e-6;
        }
    }
    const auto local=read(q.localBegin),end=read(q.localEnd);
    if(local>=times[0]&&local<=end&&end<=times[1])sample.localMs=double(end-local)*1.e-6;
    GLuint64 p=times[4];
    std::array<GLuint64,4> cuts{};
    for(size_t i=0;i<cuts.size();i++){
        cuts[i]=std::clamp(read(q.sub[i]),p,times[5]);
        sample.shading[i]=double(cuts[i]-p)*1.e-6;p=cuts[i];
    }
    sample.shading[4]=double(times[5]-p)*1.e-6;
    if(q.frame.detailed){
        auto& a=sample.passes;
        std::copy_n(sample.ms.begin(),4,a.begin());
        a[4]=sample.shading[0];a[5]=sample.shading[1];
        auto split=[&](int slot,GLuint64 upper){
            if(!q.issued[slot])return 0.;
            const auto next=std::clamp(read(q.detail[slot]),p,upper);
            const double ms=double(next-p)*1.e-6;p=next;
            return ms;
        };
        p=cuts[1];
        for(int i=0;i<7;++i)a[6+i]=split(i,cuts[2]);
        a[13]=double(cuts[2]-p)*1.e-6;
        // Forward passes and frames without a composite have no mirror work.
        if(!q.issued[int(GpuBreak::Copy)]){a[9]+=a[13];a[13]=0.;}
        a[14]=sample.shading[3];a[15]=sample.shading[4];
        p=times[5];a[16]=split(int(GpuBreak::Temporal),times[6]);
        a[17]=split(int(GpuBreak::Grade),times[6]);
        a[18]=double(times[6]-p)*1.e-6;
        if(!q.frame.scaleMode){a[17]+=a[18];a[18]=0.;}
    }
    latest=sample;
}
// Resolve one finished frame in submission order. Do not artificially wait
// for a full lap of the timestamp ring before reacting to a change in load.
void GpuTimer::poll(){
    Sample* oldest=nullptr;
    for(auto& q:ring)if(q.pending){
        if(q.frame.serial<=latest.frame.serial){q.pending=false;continue;}
        if(!oldest||q.frame.serial<oldest->frame.serial)oldest=&q;
    }
    if(!oldest)return;
    GLint ready=0;
    glGetQueryObjectiv(oldest->marks.back(),GL_QUERY_RESULT_AVAILABLE,&ready);
    if(ready)resolve(*oldest);
}
void GpuTimer::begin(bool wait,FrameInfo frame) {
    auto& q=ring[cursor];
    if(q.pending){
        GLint ready=0;glGetQueryObjectiv(q.marks.back(),GL_QUERY_RESULT_AVAILABLE,&ready);
        if(ready||wait)resolve(q);
    }
    active=!q.pending;
    if(!active){++dropped;return;}
    frame.serial=++serial;frame.detailed=details;
    q.issued.fill(false);q.frame=frame;mark(0);
}
void GpuTimer::mark(int i){
    if(active)glQueryCounter(ring[cursor].marks[i],GL_TIMESTAMP);
}
void GpuTimer::end(bool wait,double cpu){
    if(!active)return;
    mark(Timings::stages);
    auto& q=ring[cursor];
    q.frame.cpu=cpu;
    q.frame.textures=gpuStorage.textureBytes;
    q.frame.buffers=gpuStorage.bufferBytes;
    q.pending=true;
    if(wait)resolve(q);
    cursor=(cursor+1)%ring.size();
}

void Budget::configure(const Settings& s,int w,int h,bool probe){
    const bool active=!probe&&s.adaptive&&!s.upscale&&!s.rtView&&s.inspect==Inspect::Final&&
                      (s.useRays()||s.useBounce())&&s.viewMode==0;
    const Key config{w,h,s.scene,s.rt,s.rtStride,s.rtSamples,s.upscale,s.useBounce(),s.useTemporal(),s.useRays(),active,s.gpuBudget};
    if(key==config)return;
    key=config;
    sampleLevels=s.useRays()&&key.spp>1?1:0;
    rayLevels=sampleLevels+4-key.stride;
    maxLevel=active?rayLevels+4:0;
    change(forced>=0?std::min(maxLevel,forced):0);
    switches=0;
}
void Budget::change(int next){
    level=std::clamp(next,0,maxLevel);
    count=hot=cool=dwell=severe=spare=0;filtered=recent=0.;
    ++epoch;++switches;
}
void Budget::update(const Timings& t){
    if(!enabled()||forced>=0||t.frame.epoch!=epoch||t.frame.serial<=consumed)return;
    consumed=t.frame.serial;
    const auto ms=t.total();
    if(!std::isfinite(ms)||ms<=0.)return;
    // Do not react to a single cold shader compilation or a readback spike.
    if(++dwell<=2)return;
    window[count%window.size()]=ms;++count;
    auto temp=window;
    size_t n=std::min(temp.size(),size_t(count));
    std::sort(temp.begin(),temp.begin()+n);
    // Use the nearest-rank P90 once at least ten samples exist. Keep a
    // single outlier out of the decision during the short initial window.
    recent=temp[n<10?(n-1)*9/10:(9*n+9)/10-1];
    int over=0;
    for(size_t i=0;i<std::min(n,size_t(8));++i)
        over+=window[(size_t(count)-1-i)%window.size()]>key.target;
    // Seed from the median so a single outlier immediately after a reset
    // cannot dominate the next decision. Keep the full timings in the HUD.
    filtered=n<=3?temp[(n-1)/2]:.78*filtered+.22*std::min(ms,filtered*1.5);
    const double target=key.target;
    // Two different expensive frames are a more useful warning for P95
    // than a single maximum. Leave headroom if the median is rising.
    const bool pressure=(filtered>.845*target&&temp[(n-1)/2]>.845*target)||
                        recent>.92*target||over>=2;
    hot=pressure?std::min(hot+1,100):std::max(0,hot-1);
    cool=(filtered<.59*target&&recent<.69*target)?std::min(cool+1,100):0;
    severe=ms>target*1.5?std::min(severe+1,3):0;
    spare=ms<target*.46?std::min(spare+1,16):0;
    // A long stall can end abruptly. Require 16 genuinely fast frames
    // before taking this recovery path. Do not jump across ray-density
    // changes while increasing quality.
    if(level<maxLevel&&severe==3)change(level+2);
    else if(level&&spare==16)change(std::max(0,level-(level>=rayLevels+2?2:1)));
    else if(level<maxLevel&&count>=4&&hot>=3){
        int jump=filtered>target*1.10&&level<rayLevels?2:1;
        change(level+jump);
    }else if(level&&cool>=56&&dwell>=64){
        change(level-1);
    }
}
void Budget::apply(Settings& s,int& w,int& h)const{
    if(!enabled())return;
    if(sampleLevels&&level)s.rtSamples=1;
    s.rtStride=std::clamp(key.stride+std::max(0,level-sampleLevels),1,4);
    if(level>rayLevels){
        const int units=8-(level-rayLevels);
        w=(w*units+7)/8;h=(h*units+7)/8;
        s.upscale=4;
    }
}
void checkBudget(const fs::path& out){
    Settings s;
    s.chooseShowcase(2);s.rtSamples=2;
    Budget b;b.configure(s,961,541,false);
    require(b.enabled()&&b.level==0,"Budget enable");
    Timings sample;
    auto feed=[&](double ms,int n){
        for(int i=0;i<n;++i){
            ++sample.frame.serial;sample.frame.epoch=b.epoch;
            sample.ms[0]=ms;b.update(sample);
        }
    };
    feed(20,2);feed(300,1);feed(26,18);feed(150,1);feed(20,18);
    require(!b.level,"Budget ignored a spike");
    feed(27.8,30);feed(150.,1);feed(27.8,14);
    require(!b.level,"Near-budget spike stalled quality");
    feed(39.,14);
    require(b.level>0,"Budget must reduce the workload");
    const auto prev=b.level;
    auto stale=sample;stale.frame.epoch=b.epoch-1;
    for(int i=0;i<100;++i){stale.frame.serial++;b.update(stale);}
    require(prev==b.level&&b.consumed==sample.frame.serial,"Stale GPU sample");
    for(int i=0;i<80;i++)b.update(sample);
    require(prev==b.level,"Duplicate GPU sample");
    feed(85,100);
    require(b.level==b.maxLevel,"Budget floor");
    int w=961,h=541;Settings e=s;b.apply(e,w,h);
    require(w==481&&h==271&&e.rtSamples==1&&e.rtStride==4&&e.upscale==4,"Odd adaptive extent");
    feed(6,15);
    require(b.level==b.maxLevel,"Short recovery must not trigger");
    feed(6,1);
    require(b.level==b.maxLevel-2,"Sustained headroom should recover resolution");
    feed(6,520);
    require(!b.level,"Budget recovery");
    feed(55.,19);
    ++s.scene;b.configure(s,961,541,false);
    require(!b.level&&b.switches==0,"Scene reset");
    s.inspect=Inspect::Hits;b.configure(s,961,541,false);
    require(!b.enabled(),"Diagnostic must remain fixed");
    s.inspect=Inspect::Final;s.upscale=3;b.configure(s,963,571,false);
    require(!b.enabled(),"Explicit 2x modes cannot be resized again");
    s.upscale=0;s.rtStride=1;s.rtSamples=8;b.configure(s,963,571,false);
    require(b.enabled()&&b.maxLevel==8,"Full adaptive range");
    for(int i=0;i<=b.maxLevel;++i){
        int x=963,y=571;Settings active=s;b.change(i);b.apply(active,x,y);
        require(active.rtStride==std::clamp(i,1,4)&&active.rtSamples==(i?1:8),"Sample ladder");
        require(x==(963*(8-std::max(0,i-4))+7)/8&&y==(571*(8-std::max(0,i-4))+7)/8,"Scale ladder");
    }
    b.configure(s,963,571,true);require(!b.enabled(),"Coverage probes must remain fixed");
    s.chooseRays(0);s.rtStride=2;b.configure(s,963,571,false);
    require(b.enabled()&&b.sampleLevels==0&&b.maxLevel==6,"Reflection-only budget");
    s.chooseReflections(Reflections::Off);b.configure(s,963,571,false);
    require(!b.enabled(),"Raster must stay native");
    // Deterministic load model, never mixed with real GPU measurements.
    std::ofstream trace(out/"controller.csv");
    trace<<"index,phase,synthetic_ms,level,stride,width,height,epoch\n";
    s.chooseShowcase(2);b.configure(s,1280,720,false);
    int floorAt=-1,restoreAt=-1;
    for(int i=0;i<240;++i){
        int x=1280,y=720;Settings current=s;b.apply(current,x,y);
        const bool busy=i>=48&&i<100;
        double ms=(busy?98.:13.)*x*y/(1280.*720.)+32./(current.rtStride*current.rtStride);
        if(i==16)ms=205.;
        trace<<i<<','<<(busy?"pressure":"normal")<<','<<ms<<','<<b.level<<','<<current.rtStride<<','
             <<x<<','<<y<<','<<b.epoch<<'\n';
        if(i<48)require(b.level==0,"Isolated spike changed the adaptive level");
        if(b.level==b.maxLevel&&floorAt<0)floorAt=i;
        if(i>=100&&b.level==0&&restoreAt<0)restoreAt=i;
        feed(ms,1);
    }
    trace.flush();
    require(trace.good()&&floorAt>=48&&floorAt<90&&restoreAt>100&&restoreAt<240&&b.level==0,
            "Controller did not settle after transient load");
    info("Synthetic budget | pressure at 48 | floor at ",floorAt," | relief at 100 | native quality at ",restoreAt);
    info("PASS budget hysteresis, stale samples, odd extents, recovery and resets");
}
} // namespace atria
