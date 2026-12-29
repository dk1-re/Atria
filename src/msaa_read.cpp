#include "msaa_read.hpp"
#include <bit>
namespace atria {
vector<Pixel4> SampleReader::read(const Renderer& r,const Settings& s) {
    auto& t=r.targets;
    require(t.samples==4&&s.samples==4,"Sample audit requires 4x");
    constexpr int rows=32; // At 4096 px the SSBO is only 8 MiB.
    if(previousWidth!=t.w){
        buffer(scratch,sizeof(Pixel4)*rows*t.w,nullptr,GL_STREAM_READ);
        previousWidth=t.w;
    }
    vector<Pixel4> image(size_t(t.w)*t.h);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,scratch);
    glBindTextureUnit(0,t.owner.color);glBindTextureUnit(1,t.multi.depth);
    glBindTextureUnit(2,t.multi.color);
    glBindTextureUnit(3,s.deferred()?t.buffers[int(s.packed)].attributes[1]:t.multi.color);
    gather.use();gather.set("uLayout",s.deferred()?(s.packed?2:1):0);
    for(int y=0;y<t.h;y+=rows){
        int n=std::min(rows,t.h-y);
        gather.set("uY",y);
        glDispatchCompute((t.w+7)/8,(n+7)/8,1);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        glGetNamedBufferSubData(scratch,0,sizeof(Pixel4)*size_t(t.w)*n,image.data()+size_t(t.w)*y);
    }
    for(int i=0;i<4;++i)glBindTextureUnit(i,0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,0);
    checkGL("Per-sample readback");
    for(size_t i=0;i<image.size();++i)for(int lane=0;lane<4;++lane) {
        const auto& p=image[i][lane];
        if(p.blue>>16u){
            info("Bad sample xy=",i%t.w,",",i/t.w," lane=",lane," owner=",p.owner," depth=",p.depth);
            throw std::runtime_error("Invalid 4x ownership, material or HDR sample");
        }
    }
    return image;
}
// Keep the original bits of every failing lane. The two image captures
// are resolved to RGB8 and cannot identify a subpixel or an HDR-only fault.
void saveSampleDifferences(const fs::path& out,int w,int h,const char* stage,const string& view,const string& mode,const Settings& s,
                  const vector<Pixel4>& list,const vector<Pixel4>& full) {
    std::ofstream log(out/"failed-samples.csv");
    log<<"stage,view,mode,lights,pruning,x,y_gl,y_png,sample,list_owner,ref_owner,list_z,ref_z,"
         "list_r16,list_g16,list_b16,ref_r16,ref_g16,ref_b16\n"<<std::setprecision(9);
    for(size_t i=0;i<list.size();++i)for(int k=0;k<4;++k){
        const auto& a=list[i][k];const auto& b=full[i][k];
        if(a.surfaceEquals(b)&&a.colorEquals(b))continue;
        log<<stage<<','<<view<<','<<mode<<','<<s.lights<<','<<pruningName(s.pruning)<<','
           <<i%w<<','<<i/w<<','<<h-1-i/w<<','<<k<<','<<a.owner<<','<<b.owner<<','
           <<std::bit_cast<float>(a.depth)<<','<<std::bit_cast<float>(b.depth)<<','
           <<(a.rg&65535u)<<','<<(a.rg>>16)<<','<<a.blue<<','
           <<(b.rg&65535u)<<','<<(b.rg>>16)<<','<<b.blue<<'\n';
    }
    log.flush();
    if(!log.good())info("Cannot save per-sample mismatch diagnostics");
}
} // namespace atria
