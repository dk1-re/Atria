#include "renderer.hpp"
namespace atria {
// The map consumes the same status buffer as the shading commands. It is
// deliberately outside the measured frame and does not read flags back.
void Renderer::paintVisibility(Surface& output) const{
    constexpr int size=640;
    if(!output.color.id)output.init(size,size,GL_RGBA8);
    output.bind();
    glDisable(GL_CULL_FACE);glDisable(GL_STENCIL_TEST);glDisable(GL_DEPTH_TEST);
    glClearColor(.036f,.065f,.096f,1);glClear(GL_COLOR_BUFFER_BIT);
    if(stream.records.empty())return;
    auto xz=[](vec3 v){return vec2(v.x,v.z);};
    vec2 eye=xz(frameCamera.eye),low=eye,high=eye;
    for(const auto& item:items){
        low=glm::min(low,xz(item.bounds.lo));
        high=glm::max(high,xz(item.bounds.hi));
    }
    float span=1.055f*std::max({high.x-low.x,high.y-low.y,.1f});
    vec2 center=(low+high)*.5f;
    auto& pass=pipe.indirect.overview;
    pass.use();pass.set("uCenter",center);pass.set("uSpan",span);
    pass.set("uEye",(eye-center)/span);
    vec2 look=xz(frameCamera.look-frameCamera.eye);
    pass.set("uLook",glm::length(look)>.00001f?glm::normalize(look):vec2(0,-1));
    float tanHalf=std::tan(.5f*glm::radians(frameCamera.fov))*targets.w/targets.h;
    pass.set("uHalf",tanHalf);
    pass.set("uCount",int(stream.records.size()));
    glBindVertexArray(triangle);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,stream.packets);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,stream.states);
    glEnable(GL_BLEND);glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    glDrawArraysInstanced(GL_TRIANGLES,0,6,GLsizei(stream.records.size()+2));
    glDisable(GL_BLEND);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,indices);
    checkGL("Visibility overview");
}
} // namespace atria
