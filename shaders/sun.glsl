#include "splits.glsl"
layout(binding=14) uniform sampler2DArray blockerDepth;
layout(binding=15) uniform sampler2D contactMap;
uniform vec4 uTexel,uSpan;
uniform float uSunSlope;
uniform bool uContact;
#ifdef DEFERRED
uniform bool uRayShadow;
#endif
uniform int uDebugSun;
const vec2 disk[16]=vec2[16](
    vec2(0.147902,0.000000),
    vec2(-0.214186,0.196212),
    vec2(0.033505,-0.381775),
    vec2(0.278407,0.363132),
    vec2(-0.513446,-0.090821),
    vec2(0.487903,-0.310364),
    vec2(-0.163545,0.608382),
    vec2(-0.312391,-0.601487),
    vec2(0.678575,0.247813),
    vec2(-0.706610,0.291680),
    vec2(0.340891,-0.728470),
    vec2(0.252072,0.803638),
    vec2(-0.760145,-0.440517),
    vec2(0.892135,-0.196136),
    vec2(-0.544665,0.774735),
    vec2(-0.125877,-0.971355));
float filtered(int layer,vec3 q,vec2 delta,vec2 slope,float stepUV){
    vec4 at=vec4(q.xy+stepUV*delta,float(layer),q.z+dot(delta,slope));
    return texture(cascadeMap,at);
}
vec2 cascadeLight(int layer,vec3 world,vec3 normal){
    float pitch=uTexel[layer],range=uSpan[layer];
    float cosine=abs(dot(normal,uSun));
    normal*=dot(normal,uSun)<0.?-1.:1.;
    vec3 pos=world+normal*pitch*(.35+1.08*(1.-cosine));
    vec3 q=(uCascade[layer]*vec4(pos,1.)).xyz*.5+.5;
    if(any(lessThan(q,vec3(0.)))||any(greaterThan(q,vec3(1.))))return vec2(1.,0.);
    float side=float(textureSize(blockerDepth,0).x);
    float stepUV=1./side;
    q.z-=.19*pitch/range+.000001;
    // Plane-corrected comparison depth per texel, including blocker search.
    vec2 normalXY=(uCascade[layer]*vec4(normal,0.)).xy*(.5*side*pitch);
    vec2 slope=normalXY*(pitch/(max(.25,cosine)*range));
    float sum=0.,radius=0.;
    if(uSunStyle==2){
        float blockers=0.,distanceSum=0.;
        float search=clamp(8.*uSunSlope/pitch,2.,26.);
        for(int i=-1;i<12;i++){
            vec2 d=i<0?vec2(0.):disk[max(i,0)]*search;
            vec2 source=q.xy+d*stepUV;
            float z=textureLod(blockerDepth,vec3(source,float(layer)),0.).r;
            vec2 actual=(floor(source*side)+.5)-q.xy*side;
            float gap=(q.z+dot(actual,slope)-z)*range;
            if(gap>pitch*.24){distanceSum+=gap;blockers+=1.;}
        }
        // A directional disk covers receiver distance times tan(angular radius).
        radius=clamp(uSunSlope*distanceSum/max(blockers,1.)/pitch,0.,24.);
        float kernel=max(1.18,radius);
        for(int i=0;i<16;i++)sum+=filtered(layer,q,disk[i]*kernel,slope,stepUV);
        return vec2(sum/16.,radius*pitch);
    }
    for(int x=-1;x<=1;x++)for(int y=-1;y<=1;y++)
        sum+=filtered(layer,q,vec2(x,y)*1.18,slope,stepUV);
    return vec2(sum/9.,0.);
}
vec3 cascadeColor(int i) {
    const vec3 palette[5]=vec3[5](vec3(.027,.68,.56),vec3(.045,.28,.96),
        vec3(.94,.41,.055),vec3(.64,.14,.83),vec3(.22));
    return palette[clamp(i,0,4)];
}
float sunLighting(vec3 n,vec3 world,float z,out vec3 layerTint,out float width,out float occlusion){
    layerTint=vec3(.24);width=0.;occlusion=0.;
    if(!uShadows)return 1.;
#ifdef DEFERRED
    vec4 rayData=vec4(0.);
    if(uRayShadow){
        rayData=texelFetch(contactMap,ivec2(gl_FragCoord.xy),0);
        if(rayData.w>.72)return rayData.y;
    }
#endif
    float visibility=1.;
    int i=uSunStyle>0?cascadeAt(z):4;
    if(i<4){
        vec2 light=cascadeLight(i,world,n);
        float fade=fadeAt(i,z);
        if(fade>0.){
            vec2 next;
            if(i<3)next=cascadeLight(i+1,world,n);
            else next=vec2(sunlight(n,world),0.);
            light=mix(light,next,fade);
        }
        layerTint=mix(cascadeColor(i),cascadeColor(i+1),fade);
        visibility=light.x;width=light.y;
    }else visibility=sunlight(n,world);
    // Transparent surfaces are not represented by opaque screen depth.
    if(uContact&&!uBlend&&uGlass==0.){
        vec2 c=texelFetch(contactMap,ivec2(gl_FragCoord.xy),0).rg;
        if(abs(c.y-z)<max(.018,z*.008))occlusion=c.x;
    }
#ifdef DEFERRED
    if(uRayShadow)return mix(visibility,rayData.y,smoothstep(.035,.72,rayData.w));
#endif
    return visibility*(1.-occlusion);
}
