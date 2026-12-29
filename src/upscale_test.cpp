#include "effect_tests.hpp"
#include "experiment.hpp"
namespace atria {
namespace {
void crossCheck(Renderer& r,const fs::path& out){
    constexpr int w=27,h=19;
    vector<uint8_t> data(w*h*4);
    std::mt19937 rand(1797);
    for(int i=0;i<w*h;++i)for(int c=0;c<4;++c)
        data[i*4+c]=uint8_t(c==3?255:i/w<5?37:rand()%256);
    Surface source;source.init(w,h,GL_RGBA8);
    glTextureSubImage2D(source.color,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
    r.sr.execute(r.pipe.upsample,source,3,2*w-1,2*h-1);
    const auto gpu=readPixels(r.sr.screen);
    auto sample=[&](int x,int y){
        auto i=(std::clamp(y,0,h-1)*w+std::clamp(x,0,w-1))*4;
        return vec3(data[i],data[i+1],data[i+2])/255.f;
    };
    const auto lum=[](vec3 c){return glm::dot(c,vec3(.25f,.5f,.25f));};
    double mae=0;int peak=0,n=0;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        vec3 c=sample(x,y);
        float Y=lum(c),energy=0;
        float features[25];
        for(int i=0;i<25;++i){
            auto d=lum(sample(x+i%5-2,y+i/5-2))-Y;
            features[i]=d;energy+=d*d;
        }
        const float scale=std::sqrt(energy/25+.000625f);
        for(float& v:features)v/=scale;
        features[12]=2*Y-1;
        vec4 pred=energy<1.e-8f?vec4(Y):glm::clamp(Y+scale*r.sr.model.predict(features),0.f,1.f);
        for(int k=0;k<4;++k){
            int ox=k&1,oy=k/2,x1=x+2*ox-1,y1=y+2*oy-1;
            if(x*2+ox>=2*w-1||y*2+oy>=2*h-1)continue;
            vec3 q=(9.f*c+3.f*(sample(x1,y)+sample(x,y1))+sample(x1,y1))/16.f;
            vec3 rgb=glm::clamp(q+pred[k]-lum(q),0.f,1.f);
            int index=((2*y+oy)*(2*w-1)+2*x+ox)*4;
            require(gpu[index+3]==255,"SR alpha mismatch at clipped edge");
            for(int i=0;i<3;i++){
                int e=std::abs(int(gpu[index+i])-int(rgb[i]*255.f+.5f));
                mae+=e;peak=std::max(peak,e);++n;
            }
        }
    }
    mae/=n;
    info("2x neural CPU/GPU | ",n," RGB components | peak ",peak," MAE ",mae);
    require(peak<=2&&mae<.5,"SR CPU/GPU mismatch");
    savePng(out/"sr-pattern.png",2*w-1,2*h-1,gpu);
}
struct Score{double mae,psnr,ssim;};
Score quality(const vector<uint8_t>& p,const vector<uint8_t>& target,int w,int h){
    const auto mae=errorRGB(p,target);
    double square=0,sum=0;int tiles=0;
    for(int j=0;j<h;j+=8)for(int i=0;i<w;i+=8){
        double a=0,b=0,aa=0,bb=0,ab=0,n=0;
        for(int y=j;y<std::min(h,j+8);++y)for(int x=i;x<std::min(w,i+8);++x){
            size_t k=4*(size_t(y)*w+x);
            for(int c=0;c<3;++c){
                double d=int(p[k+c])-int(target[k+c]);square+=d*d;
            }
            auto luma=[&](const auto& v){return (.2126*v[k]+.7152*v[k+1]+.0722*v[k+2])/255.;};
            double u=luma(p),v=luma(target);a+=u;b+=v;aa+=u*u;bb+=v*v;ab+=u*v;++n;
        }
        a/=n;b/=n;
        sum+=((2*a*b+.0001)*(2*(ab/n-a*b)+.0009))/((a*a+b*b+.0001)*(aa/n-a*a+bb/n-b*b+.0009));
        ++tiles;
    }
    return {mae,10*std::log10(255.*255.*3.*w*h/std::max(1.e-9,square)),sum/tiles};
}
}
void testUpscale(Renderer& r,const fs::path& out,Settings s,int w,int h,int repeats){
    require(s.inspect==Inspect::Final&&s.viewMode==0,"Use final view for super-resolution");
    s.chooseAA(0);s.upscale=0;
    crossCheck(r,out);
    constexpr const char* names[]={"native","linear","cubic","neural"};
    if(!repeats){
        vector<uint8_t> source,native;
        for(int mode:{0,1,2,3,0}){
            s.upscale=mode;r.render(s,w,h,true);
            auto& image=r.finalSurface();
            require(image.width==w&&image.height==h,"Incorrect presentation size");
            auto raw=readPixels(r.targets.output);
            auto frame=readPixels(image);
            if(mode==0){
                if(native.empty())native=frame;
                else require(errorRGB(native,frame)<.015,"SR changed the native pass");
            }else{
                require(r.targets.w==(w+1)/2&&r.targets.h==(h+1)/2,"Invalid SR grid");
                if(source.empty())source=raw;
                else require(errorRGB(raw,source)<.015,"SR baselines used different inputs");
                require(errorRGB(native,frame)<32,"Unexpected SR deviation");
            }
            savePng(out/(string(names[mode])+".png"),w,h,frame);
        }
        checkGL("SR validation");info("PASS 2x inference, shared inputs, odd extent, native restoration");return;
    }
    require(w%2==0&&h%2==0&&w<=2560&&h<=1440&&repeats>=4,"SR benchmark requires even 2x dimensions, up to 2560x1440 and four repeats");
    auto target=referenceAA(r,s,w,h);savePng(out/"reference.png",w,h,target);
    std::ofstream csv(out/"sr.csv"),raw(out/"sr-samples.csv");
    csv<<"scene,width,height,method,frames,mae,psnr_db,ssim_blocks,gpu_ms,p95_ms,post_ms,cpu_ms\n"<<std::setprecision(10);
    raw<<"method,index,gpu_ms,post_ms,cpu_ms\n"<<std::setprecision(10);
    vector<uint8_t> input;
    for(int mode=0;mode<4;++mode){
        s.upscale=mode;
        vector<Record> data;
        for(int i=-8;i<repeats;++i){
            r.render(s,w,h,true);if(i<0)continue;
            data.push_back({r.cpuSubmitMs,r.timer.latest});
            raw<<names[mode]<<','<<i<<','<<r.timer.latest.total()<<','<<r.timer.latest.ms[5]<<','<<r.cpuSubmitMs<<'\n';
        }
        if(mode==1){
            input=readPixels(r.targets.output);savePng(out/"input.png",w/2,h/2,input);
        }else if(mode>1)require(errorRGB(input,readPixels(r.targets.output))<.015,"Different SR inputs");
        const auto frame=readPixels(r.finalSurface());
        auto score=quality(frame,target,w,h);
        savePng(out/(string(names[mode])+".png"),w,h,frame);
        csv<<s.name<<','<<w<<','<<h<<','<<names[mode]<<','<<repeats<<','<<score.mae<<','<<score.psnr<<','<<score.ssim
           <<','<<quantile(data,6,.5)<<','<<quantile(data,6,.95)<<','<<quantile(data,5,.5)<<','<<quantile(data,-1,.5)<<'\n';
        info("SR ",names[mode]," | RGB ",score.psnr," dB | MAE ",score.mae," | GPU ",quantile(data,6,.5)," ms");
    }
    csv.flush();raw.flush();require(csv.good()&&raw.good(),"Cannot save SR metrics");
    checkGL("SR comparison");info("PASS full-frame super-resolution comparison");
}
} // namespace atria
