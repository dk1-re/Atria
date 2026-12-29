#include "learning.hpp"
#include <locale>
namespace atria {
void Network::load(const fs::path& file,const string& task,std::array<int,4> expected){
    std::ifstream f(file);f.imbue(std::locale::classic());
    int version=0;
    string magic,kind,extra;
    std::array<int,4> dimensions{};
    f>>magic>>version>>kind;
    for(int& d:dimensions)f>>d;
    const string bad="Invalid "+task+" model: "+utf8(file.filename());
    require(f.good()&&magic=="ATRIA_MLP"&&version==1&&kind==task&&dimensions==expected,bad);
    size_t count=0;
    for(int d:dimensions)require(d>0&&d<=32,bad);
    require(dimensions.back()<=4,bad);
    for(int i=1;i<4;++i)count+=(dimensions[i-1]+1)*dimensions[i];
    vector<float> values(count);
    for(float& x:values)require(bool(f>>x)&&std::isfinite(x)&&std::abs(x)<=64.f,bad);
    require(!(f>>extra)&&f.eof(),bad);
    // Pad the last vec4 for scalar-output networks.
    values.resize((count+3)/4*4,0.f);
    Buffer prepared;buffer(prepared,values.size()*sizeof(float),values.data(),GL_STATIC_DRAW);
    checkGL("Weight upload");
    gpu=std::move(prepared);shape=dimensions;parameters=std::move(values);
    info("Model ",task," | ",count," parameters | ",shape[0]," -> ",shape[1]," -> ",shape[2]," -> ",shape[3]);
}
vec4 Network::predict(const float* features) const{
    require(!parameters.empty(),"Model not loaded");
    std::array<float,32> v{},next{};
    std::copy_n(features,shape[0],v.begin());
    const float* p=parameters.data();
    for(int layer=1;layer<=3;++layer){
        const int m=shape[layer-1],n=shape[layer];
        for(int j=0;j<n;++j){
            float value=p[m*n+j];
            for(int i=0;i<m;++i)value+=v[i]*p[i*n+j];
            next[j]=layer!=3&&value<0?.125f*value:value;
        }
        p+=(m+1)*n;v=next;
    }
    vec4 out(0);
    for(int j=0;j<shape[3];++j)out[j]=v[j];
    return out;
}
void Upscale::execute(const Program& shader,const Surface& input,int mode,int width,int height){
    require((mode==4&&input.width<=width&&input.height<=height)||
            (mode>=1&&mode<=3&&input.width==(width+1)/2&&input.height==(height+1)/2),"Invalid reconstruction dimensions");
    if(screen.width!=width||screen.height!=height)screen.init(width,height,GL_RGBA8);
    if(mode!=4&&mode!=3&&!model.gpu.id)buffer(model.gpu,357*sizeof(vec4));
    if(mode==3&&model.parameters.empty())model.load(root/"models"/"sr.mlp","sr",{25,32,16,4});
    active=true;
    if(mode==4){
        glBlitNamedFramebuffer(input.fbo,screen.fbo,0,0,input.width,input.height,0,0,width,height,GL_COLOR_BUFFER_BIT,GL_LINEAR);
        return;
    }
    glBindTextureUnit(0,input.color);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,model.gpu);
    glBindBufferBase(GL_UNIFORM_BUFFER,3,model.gpu);
    glBindImageTexture(0,screen.color,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA8);
    shader.set("uMode",mode);shader.use();
    glDispatchCompute((input.width+7)/8,(input.height+7)/8,1);
    glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|
                    GL_SHADER_IMAGE_ACCESS_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT);
    glBindImageTexture(0,0,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA8);
    glBindBufferBase(GL_UNIFORM_BUFFER,3,0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,0);glBindTextureUnit(0,0);
}
} // namespace atria
