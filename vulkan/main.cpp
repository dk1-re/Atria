#include "render.hpp"
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include <cmath>
namespace mobile {
struct Options{
    fs::path folder="vk-captures";
    uint32_t width=1280,height=720,frames=48,adapter=0;
    bool wide=false,validation=false;
};
template<typename T>Options options(int argc,T** argv){
    Options opt;
    for(int i=1;i<argc;++i){
        auto key=fs::path(argv[i]).string();
        auto value=[&]{ensure(i+1<argc,"Missing value for "+key);return fs::path(argv[++i]);};
        auto number=[&]{
            auto v=value().string();
            ensure(!v.empty()&&v.size()<=6&&v.find_first_not_of("0123456789")==string::npos,"Invalid "+key);
            return uint32_t(std::stoul(v));
        };
        if(key=="--width")opt.width=number();
        else if(key=="--height")opt.height=number();
        else if(key=="--frames")opt.frames=number();
        else if(key=="--out")opt.folder=value();
        else if(key=="--adapter")opt.adapter=number();
        else if(key=="--wide")opt.wide=true;
        else if(key=="--validation")opt.validation=true;
        else throw std::runtime_error("Expected --width, --height, --frames, --adapter, --out, --wide or --validation");
    }
    ensure(opt.width>=96&&opt.height>=64&&opt.width<=4096&&opt.height<=4096&&
           uint64_t(opt.width)*opt.height<=9000000&&opt.frames>=2&&opt.frames<=4096,
           "Choose 96x64 to 4096x4096 (up to 9 MP) and 2 to 4096 frames");
    return opt;
}
void save(const fs::path& name,VkExtent2D extent,const vector<uint8_t>& data){
    std::ofstream file(name,std::ios::binary);
    auto write=[](void* stream,void* bytes,int count){static_cast<std::ofstream*>(stream)->write(static_cast<const char*>(bytes),count);};
    const int result=stbi_write_png_to_func(write,&file,int(extent.width),int(extent.height),4,data.data(),int(extent.width*4));
    file.flush();ensure(file.good()&&result,"Failed to save Vulkan screenshot");
}
double percentile(vector<double> v,double q){
    std::sort(v.begin(),v.end());
    const double position=q*(v.size()-1);
    size_t lo=size_t(position),hi=std::min(lo+1,v.size()-1);
    return v[lo]+(position-lo)*(v[hi]-v[lo]);
}
int run(Options opt){
    fs::create_directories(opt.folder);
    std::ofstream result(opt.folder/"subpasses.csv"),timings(opt.folder/"samples.csv"),device(opt.folder/"device.txt");
    ensure(result.good()&&timings.good()&&device.good(),"Cannot write Vulkan reports");
    Context ctx;ctx.init(opt.adapter,opt.validation);
    device<<"device="<<ctx.properties.deviceName<<"\nvendor="<<ctx.properties.vendorID<<"\ndevice_id="<<ctx.properties.deviceID
          <<"\ndriver="<<ctx.properties.driverVersion<<"\napi_version="<<ctx.properties.apiVersion
          <<"\nqueue_family="<<ctx.family<<"\ntimestamp_bits="<<ctx.timestampBits<<"\ntimestamp_period_ns="<<ctx.properties.limits.timestampPeriod
          <<"\ndepth_format="<<int(ctx.depthFormat)<<"\nvalidation_requested="<<opt.validation<<'\n';
    const VkExtent2D extent{opt.width,opt.height};
    auto scene=orbit::scene(float(opt.width)/opt.height);
    Resources shared(ctx);
    const uint32_t meshCount=uint32_t(scene.size()-3);
    auto vertices=shared.buffer(scene.size()*sizeof(orbit::Vertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    shared.transfer(vertices,scene.data(),true);
    result<<"layout,mode,width,height,triangles,frames,gpu_median_ms,gpu_p95_ms,cpu_submit_wait_median_ms,"
            "logical_store_reload_bytes,transient_g_buffers,lazy_g_buffers,max_rgb_difference,mae,output_stddev\n";
    timings<<"layout,mode,round,order,gpu_ms,cpu_submit_wait_ms\n";
    result<<std::setprecision(10);timings<<std::setprecision(10);
    constexpr const char* name[]={"split","subpasses"};
    for(int wide=0;wide<=int(opt.wide);++wide){
        const string layout=wide?"rgba16f":"rgba8";
        Variant split(ctx),merged(ctx);
        split.init(extent,vertices,meshCount,false,wide!=0);merged.init(extent,vertices,meshCount,true,wide!=0);
        Variant* runs[]={&split,&merged};
        vector<double> gpu[2],cpu[2];
        for(int frame=-8;frame<int(opt.frames);++frame)for(int order=0;order<2;++order){
            int i=order^((frame+8)&1);
            runs[i]->record(false);
            auto start=std::chrono::steady_clock::now();
            double elapsed=ctx.submit();
            double wall=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            if(frame<0)continue;
            if(ctx.timestampBits)ensure(std::isfinite(elapsed)&&elapsed>0.&&elapsed<60000,"Invalid Vulkan timestamp");
            gpu[i].push_back(elapsed);cpu[i].push_back(wall);
            timings<<layout<<','<<name[i]<<','<<frame<<','<<order<<',';
            if(ctx.timestampBits)timings<<elapsed;
            timings<<','<<wall<<'\n';
        }
        // Transfer only after the measured rounds. Both variants use the
        // same format, triangles, projection, shaders, clear values and draws.
        auto a=split.capture(),b=merged.capture();
        double avg=0,second=0,delta=0;int peak=0;
        ensure(a.size()==b.size()&&a.size()==size_t(opt.width)*opt.height*4,"Readback size mismatch");
        for(size_t j=0;j<a.size();j+=4){
            ensure(a[j+3]==255&&b[j+3]==255,"Missing Vulkan fragment coverage");
            double luma=(a[j]+2*a[j+1]+a[j+2])*.25;
            avg+=luma;second+=luma*luma;
            for(int c=0;c<3;++c){
                int error=std::abs(int(a[j+c])-int(b[j+c]));peak=std::max(peak,error);delta+=error;
            }
        }
        const double pixels=double(opt.width)*opt.height;
        avg/=pixels;delta/=3.*pixels;
        double sigma=std::sqrt(std::max(0.,second/pixels-avg*avg));
        save(opt.folder/(layout+"-split.png"),extent,a);save(opt.folder/(layout+"-subpasses.png"),extent,b);
        ensure(sigma>12.&&peak<=1&&delta<=.002,"Unequal Vulkan paths or degenerate image");
        const auto transfer=uint64_t(opt.width)*opt.height*(wide?32:16);
        for(int i=0;i<2;++i){
            int lazy=int(runs[i]->a.lazy)+int(runs[i]->b.lazy);
            result<<layout<<','<<name[i]<<','<<opt.width<<','<<opt.height<<','<<meshCount/3<<','<<opt.frames<<',';
            if(ctx.timestampBits)result<<percentile(gpu[i],.5);
            result<<',';
            if(ctx.timestampBits)result<<percentile(gpu[i],.95);
            result<<','<<percentile(cpu[i],.5)<<','<<(i?0:transfer)<<','<<(i?2:0)<<','<<lazy<<','<<peak<<','<<delta<<','<<sigma<<'\n';
            std::cout<<layout<<' '<<name[i]<<" | "<<meshCount/3<<" triangles | ";
            if(ctx.timestampBits)std::cout<<percentile(gpu[i],.5)<<" ms GPU | ";
            std::cout<<percentile(cpu[i],.5)<<" ms submit + wait | lazy "<<lazy<<"/2\n";
        }
        std::cout<<"Peak difference "<<peak<<" | MAE "<<delta<<" | explicit intermediate stores + loads: "
                 <<transfer<<" -> 0 bytes (logical estimate, not a DRAM counter)\n";
    }
    result.flush();timings.flush();device.flush();
    ensure(result.good()&&timings.good()&&device.good(),"Vulkan report write failed");
    std::cout<<"PASS Vulkan render pass equivalence\n";
    return 0;
}
} // namespace mobile
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
#else
int main(int argc,char** argv){
#endif
    try{return mobile::run(mobile::options(argc,argv));}
    catch(const std::exception& e){std::cerr<<"Vulkan test stopped: "<<e.what()<<'\n';return 1;}
}
