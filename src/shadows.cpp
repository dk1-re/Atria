#include "renderer.hpp"

namespace atria {
void Renderer::setShadowFilter(GLuint map) {
    glTextureParameteri(map,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
    glTextureParameteri(map,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
    glTextureParameteri(map,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTextureParameteri(map,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTextureParameteri(map,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTextureParameteri(map,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTextureParameteri(map,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
}
void Renderer::invalidatePoints() {
    for(auto& slot:pointCache)for(auto& face:slot)face=ShadowState{};
}
void Renderer::resizePointMaps(int requested) {
    if(allocatedCubes==requested)return;
    require(requested>=0&&requested<=maxLocalShadows,"Invalid cube count");
    Texture pending;
    if(requested) {
        glCreateTextures(GL_TEXTURE_CUBE_MAP_ARRAY,1,&pending.id);
        glTextureStorage3D(pending,1,GL_DEPTH_COMPONENT24,pointSize,pointSize,6*requested);
        pending.storage(texturePayload(GL_DEPTH_COMPONENT24,pointSize,pointSize,6*requested));
        setShadowFilter(pending);
        GLint layers=0,bits=0;
        glGetTextureLevelParameteriv(pending,0,GL_TEXTURE_DEPTH,&layers);
        glGetTextureLevelParameteriv(pending,0,GL_TEXTURE_DEPTH_SIZE,&bits);
        checkGL("Allocate point shadow maps");
        require(layers==6*requested&&bits>=24,"Unexpected shadow map storage");
    }
    glNamedFramebufferTexture(pointFbo,GL_DEPTH_ATTACHMENT,0,0);
    glBindTextureUnit(9,0);
    pointShadow=std::move(pending);
    allocatedCubes=requested;
    invalidatePoints();
}
void Renderer::shadows(const Settings& s) {
    sunRebuilt=false;redrawnFaces=activeCubes=pointDraws=0;
    redrawMask.fill(0);slotToLight.fill(-1);
    if(s.localShadows) {
        for(size_t i=0;i<lightData.size();++i) {
            int slot=int(lightData[i].energy.w);
            if(slot<0)continue;
            require(slot==activeCubes,"Non-contiguous shadow slots");
            slotToLight.at(slot)=int(i);
            ++activeCubes;
        }
    }
    resizePointMaps(activeCubes);
    const float dim=s.shadowExtent;
    const vec3 up=std::abs(sun.z)>.999f?vec3(0,1,0):vec3(0,0,1);
    mat4 view=glm::lookAt(s.shadowCenter+sun*s.shadowDistance,s.shadowCenter,up);
    lightVP=glm::ortho(-dim,dim,-dim,dim,.1f,s.shadowDistance*2+3)*view;
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);
    if(s.shadows) {
        vector<CasterStamp> casters;
        for(auto& item:items)if(item.castsShadow)casters.push_back({item.model,item.transform});
        if(!sunlight.valid||lightVP!=cachedLightVP||casters!=sunlight.casters) {
            sunShadow.bind();glClear(GL_DEPTH_BUFFER_BIT);
            glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1.6f,2.f);
            pipe.depth.use();pipe.depth.set("uVP",lightVP);
            drawScene(pipe.depth,Pass::Shadow,lightVP);
            glDisable(GL_POLYGON_OFFSET_FILL);
            sunlight={true,vec4(sun,0),std::move(casters)};
            cachedLightVP=lightVP;sunRebuilt=true;++sunUpdates;
        }
    }
    if(s.useCascades())sunCascades(s);
    else if(cascades.size)cascades.release();
    timer.markLocal();
    if(!activeCubes)return;
    static const vec3 dirs[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    static const vec3 ups[]={{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}};
    for(int slot=0;slot<activeCubes;++slot) {
        const vec4 sphere=lightData.at(slotToLight[slot]).sphere;
        const vec3 p(sphere);
        const mat4 proj=glm::perspective(glm::half_pi<float>(),1.f,.035f,sphere.w);
        for(int face=0;face<6;++face) {
            const auto pv=proj*glm::lookAt(p,p+dirs[face],ups[face]);
            auto& state=pointCache[slot][face];
            // Each face tracks all possible casters, including ones invisible
            // to the eye. Compare both sets so leaving a face also clears it.
            vector<CasterStamp> casters;casters.reserve(items.size());
            for(const auto& item:items) {
                if(!item.castsShadow||!item.bounds.touches(sphere))continue;
                if(s.faceCache&&!Frustum(pv*item.transform).sees(item.model->bounds))continue;
                casters.push_back({item.model,item.transform});
            }
            if(state.valid&&state.source==sphere&&state.casters==casters)continue;
            if(!redrawMask[slot]) {
                glBindFramebuffer(GL_FRAMEBUFFER,pointFbo);glViewport(0,0,pointSize,pointSize);
                pipe.radial.use();pipe.radial.set("uSource",sphere);++pointUpdates;
            }
            glNamedFramebufferTextureLayer(pointFbo,GL_DEPTH_ATTACHMENT,pointShadow,0,slot*6+face);
            require(glCheckNamedFramebufferStatus(pointFbo,GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Cube shadow framebuffer");
            glClear(GL_DEPTH_BUFFER_BIT);
            pipe.radial.set("uVP",pv);
            pointDraws+=drawScene(pipe.radial,Pass::Shadow,pv,&sphere);
            ++redrawnFaces;redrawMask[slot]|=1u<<face;
            state={true,sphere,std::move(casters)};
        }
    }
}
} // namespace atria
