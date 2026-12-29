#include "common.glsl"
#include "decode.glsl"
layout(binding=0) uniform sampler2D albedoMetal;
layout(binding=1) uniform sampler2D normalRough;
layout(binding=2) uniform sampler2D emission;
layout(binding=3) uniform sampler2D geometry;
layout(binding=4) uniform sampler2D zMap;
layout(binding=5) uniform samplerCube environmentMap;
layout(binding=6) uniform sampler2D brdfMap;
layout(binding=7) uniform sampler2D aoMap;
layout(binding=8) uniform sampler2D ranges;
layout(binding=9) uniform samplerCube probe0;
layout(binding=10) uniform samplerCube probe1;
layout(binding=11) uniform sampler2D opaqueFrame;
layout(location=0) out vec4 result;
layout(location=1) out vec4 diagnostic;
layout(binding=12) uniform sampler2D bounceMap;
layout(binding=15) uniform sampler2D bounceGuide;
uniform int uRayStride;
uniform bool uHasAO,uHasSSR,uTraced;
uniform float uAmbient,uAOScale,uGain;
uniform vec3 uIndirect,uPoint[2],uCenter[2],uHalfSize[2];
uniform int uSteps,uLastLevel,uHiLevel,uInspect,uCount;

vec4 tracedReflection(vec3 view,vec3 n,out float outside){
    vec2 pos=(gl_FragCoord.xy-(float(uRayStride/2)+.5))/float(uRayStride);
    ivec2 base=ivec2(floor(pos)),size=textureSize(bounceGuide,0);
    vec2 f=fract(pos);vec4 matches=vec4(0.);
    float support=0.;outside=0.;
    vec3 localNormal=mat3(uView)*n;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec2 q=clamp(base+ivec2(x,y),ivec2(0),size-1);
        vec4 g=texelFetch(bounceGuide,q,0);
        if(g.w<=0.)continue;
        float w=(x==0?1.-f.x:f.x)*(y==0?1.-f.y:f.y);
        w*=smoothstep(.79,.993,dot(n,g.xyz));
        vec2 xy=min(vec2(q*uRayStride+uRayStride/2)+.5,uViewport-.5);
        vec3 from=viewPosition(xy/uViewport,g.w);
        w*=1.-smoothstep(.0015,.012,abs(dot(from-view,localNormal))/max(.65,-view.z));
        support+=w;
        vec4 light=texelFetch(bounceMap,q,0);
        if(light.a==0.)continue;
        matches+=vec4(light.rgb,1.)*w;
        if(light.a<0.)outside+=w;
    }
    matches.rgb/=max(.0001,matches.w);
    outside/=max(.0001,matches.w);
    matches.w=smoothstep(.01,.42,support)*matches.w/max(.0001,support);
    return matches;
}
vec3 projectView(vec3 p){
    float z=-p.z;
    return vec3(.5+.5*p.xy/(z*uTanHalf)+uJitter,
                uClip.y*(z-uClip.x)/(z*(uClip.y-uClip.x)));
}
float edgeWeight(vec2 tc){
    vec2 edge=min(tc,1.-tc);
    return smoothstep(.003,.063,min(edge.x,edge.y));
}
struct Hit {vec2 uv;float confidence,footprint,cost;};
Hit trace(vec3 origin,vec3 direction,float rough){
    Hit hit=Hit(vec2(0.),0.,0.,0.);
    float distanceLimit=min(36.,uClip.y);
    if(direction.z>.0001)distanceLimit=min(distanceLimit,(-uClip.x*1.01-origin.z)/direction.z);
    if(direction.z<-.0001)distanceLimit=min(distanceLimit,(-uClip.y-origin.z)/direction.z);
    if(distanceLimit<.03||origin.z>=-uClip.x)return hit;
    vec3 start=projectView(origin);
    vec3 delta=projectView(origin+direction*distanceLimit)-start;
    vec2 lengthPixels=abs(delta.xy*uViewport);
    float longest=max(lengthPixels.x,lengthPixels.y);
    if(longest<1.)return hit;
    float pixel=1./longest;
    float t=pixel*1.35;
    int level=min(1,uLastLevel);
    int top=min(uLastLevel,7);
    // D24 depth is affine along the projected segment. Test the *whole*
    // interval in each visited cell. Descend on overlap, ascend on a skip.
    for(int i=0;i<uSteps&&t<1.;++i){
        hit.cost=float(i+1)/float(uSteps);
        vec3 q=start+t*delta;
        if(any(lessThan(q.xy,vec2(0.)))||any(greaterThanEqual(q.xy,vec2(1.))))break;
        ivec2 extent=textureSize(ranges,level);
        ivec2 cell=min(ivec2(q.xy*vec2(extent)),extent-1);
        vec2 bounds=texelFetch(ranges,cell,level).rg;
        vec2 next=(vec2(cell)+step(vec2(0.),delta.xy))/vec2(extent);
        float tx=abs(delta.x)<1.e-8?2.:(next.x-start.x)/delta.x;
        float ty=abs(delta.y)<1.e-8?2.:(next.y-start.y)/delta.y;
        float end=min(1.,max(t,min(tx,ty)));
        float d1=start.z+end*delta.z;
        float z0=linearZ(min(q.z,d1)),z1=linearZ(max(q.z,d1));
        float nearest=linearZ(bounds.x);
        float slab=clamp(.012*linearZ(bounds.y),.026,.23);
        bool overlap=bounds.x<1.&&z1>=nearest-.002&&z0<=linearZ(bounds.y)+slab;
        if(overlap&&level>0){level--;continue;}
        if(overlap){
            float contact=abs(delta.z)<1.e-8?t:clamp((bounds.x-start.z)/delta.z,t,end);
            vec2 tc=start.xy+delta.xy*contact;
            vec3 at=viewPosition(tc,nearest);
            float distanceHit=length(at-origin),advance=dot(at-origin,direction);
            vec4 g=texelFetch(geometry,cell,0);
            vec3 normal=mat3(uView)*(uPacked?decodeNormal(g.xy):normalize(g.xyz));
            float facing=-dot(direction,normal);
            // Skip the mirror itself, nearly tangential intersections and
            // reverse-facing surfaces where a depth buffer has no back layer.
            if(advance>.038&&distanceHit>.045&&facing>.025&&contact>1.6*pixel){
                float edge=edgeWeight(tc)*smoothstep(1.6,4.5,contact/pixel);
                float depthFade=1.-smoothstep(.45*slab,slab,max(0.,z0-nearest));
                hit.uv=tc;
                hit.confidence=edge*depthFade*smoothstep(.025,.25,facing)*
                    (1.-smoothstep(.24,.66,rough))*(1.-smoothstep(.7,1.,contact));
                hit.footprint=rough*rough*distanceHit*uViewport.y/max(.1,2.*nearest*uTanHalf.y);
                return hit;
            }
        }
        t=max(t+pixel*.02,end+pixel*.008);
        level=min(top,level+1);
    }
    return hit;
}
vec3 localLight(int i,vec3 world,vec3 direction,float rough,out float weight){
    vec3 rel=world-uCenter[i],dist=abs(rel)/uHalfSize[i];
    weight=1.-smoothstep(.66,1.,max(dist.x,max(dist.y,dist.z)));
    if(weight<=0.)return vec3(0.);
    vec3 side=mix(vec3(-1.),vec3(1.),greaterThanEqual(direction,vec3(0.)));
    vec3 exitDistance=(uHalfSize[i]-side*rel)/max(abs(direction),vec3(1.e-6));
    vec3 hit=world+direction*min(exitDistance.x,min(exitDistance.y,exitDistance.z));
    vec3 corrected=hit-uPoint[i];
    return i==0?textureLod(probe0,corrected,rough*7.).rgb:textureLod(probe1,corrected,rough*7.).rgb;
}
void main(){
    ivec2 p=ivec2(gl_FragCoord.xy);
    vec2 uv=gl_FragCoord.xy/uViewport;
    result=texelFetch(opaqueFrame,p,0);
    diagnostic=vec4(0.);
    float depth=texelFetch(zMap,p,0).r;
    if(uInspect==3){
        vec2 rg=textureLod(ranges,uv,float(uHiLevel)).rg;
        vec2 z=vec2(linearZ(rg.x),linearZ(rg.y));
        vec2 value=1.-log(z/uClip.x)/log(uClip.y/uClip.x);
        diagnostic.rgb=clamp(vec3(value.x,value.y,2.*(value.x-value.y)),0.,1.);
    }
    if(depth>=1.)return;
    vec4 a=texelFetch(albedoMetal,p,0);
    vec3 base,n,geo;float rough,occlusion,fade;
    decodeSurface(a,texelFetch(normalRough,p,0),texelFetch(emission,p,0),texelFetch(geometry,p,0),
                  base,n,geo,rough,occlusion,fade);
    if(rough>=.78)return;
    float z=uClip.x/((1.-depth)+depth*(uClip.x/uClip.y));
    vec3 view=viewPosition(uv,z);
    vec3 world=uEye+transpose(mat3(uView))*view;
    vec3 v=normalize(uEye-world);
    vec3 reflected=reflect(-v,n);
#ifdef TRACE_COMPOSITE
    // In the final BVH view there is no SSR or local probe contribution.
    // A miss only applies the original HDR clamp. It needs neither BRDF nor
    // IBL lookups. Keep the signed hit metadata used by diagnostics.
    vec3 raw=result.rgb;
    result.rgb=clamp(raw,0.,500.);
    if(rough>=.68||dot(reflected,geo)<=.002)return;
    float outside;
    vec4 bounce=tracedReflection(view,n,outside);
    float confidence=bounce.a*(1.-smoothstep(.42,.68,rough));
    diagnostic=vec4(0.,0.,outside,confidence);
    if(confidence<=0.)return;
    result.rgb=raw;
    vec3 global=textureLod(environmentMap,reflected,rough*7.).rgb*uAmbient;
    vec3 incoming=mix(global,bounce.rgb,confidence);
#else
    vec3 global=textureLod(environmentMap,reflected,rough*7.).rgb*uAmbient;
    vec3 incoming=global;
    vec3 total=vec3(0.);
    vec2 weights=vec2(0.);
    for(int i=0;i<uCount;i++){
        float w;
        vec3 light=localLight(i,world,reflected,rough,w);
        weights[i]=w;total+=light*w;
    }
    float sum=weights.x+weights.y;
    if(sum>0.)incoming=mix(global,total/max(.0001,sum),min(sum,1.));
    Hit hit=Hit(vec2(0.),0.,0.,0.);
    if(uHasSSR&&rough<.66&&dot(reflected,geo)>.005){
        vec3 origin=view+mat3(uView)*geo*max(.009,.00085*z);
        hit=trace(origin,mat3(uView)*reflected,rough);
        if(hit.confidence>0.){
            float mip=clamp(log2(max(hit.footprint*.52,1.)),0.,6.);
            vec3 bounce=textureLod(opaqueFrame,hit.uv,mip).rgb;
            incoming=mix(incoming,bounce,hit.confidence);
        }
    }
    float outside=0.;
    if(uTraced&&rough<.68&&dot(reflected,geo)>.002){
        vec4 bounce=tracedReflection(view,n,outside);
        hit.confidence=bounce.a*(1.-smoothstep(.42,.68,rough));
        hit.cost=outside;
        incoming=mix(incoming,bounce.rgb,hit.confidence);
    }
#endif
    float factor=uGain*(1.-smoothstep(.54,.78,rough));
    if(uHasAO)occlusion*=clamp(1.-(1.-textureLod(aoMap,uv,0.).r)*uAOScale,.035,1.);
    if(fade>=0.)factor*=.64*(1.-fade);
    vec2 split=textureLod(brdfMap,vec2(max(.0001,dot(n,v)),rough),0.).rg;
    vec3 response=mix(vec3(.04),base,a.a)*split.x+split.y;
    // Replace only the environment specular term already present in lighting.
    result.rgb=clamp(result.rgb+(incoming-global)*response*occlusion*factor*uIndirect,0.,500.);
#ifndef TRACE_COMPOSITE
    if(uInspect==4)diagnostic.rgb=pow(max(incoming/(1.+incoming),0.),vec3(.45455));
    if(uInspect==5)diagnostic.rgb=mix(vec3(.03,.055,.10),mix(vec3(.12,1.,.81),vec3(1.,.48,.095),outside),hit.confidence);
    if(uInspect==6)diagnostic.rgb=(vec3(.99,.49,.12)*weights.x+vec3(.13,.67,.99)*weights.y)/max(1.,sum)*(1.-hit.confidence);
    if(uInspect==7)diagnostic.rgb=mix(vec3(.04,.11,.18),vec3(1.,.25,.09),hit.cost);
    if(uInspect<3)diagnostic.rgb=vec3(weights,hit.cost);
    diagnostic.a=hit.confidence;
#endif
}
