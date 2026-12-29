// Shared lighting for forward surfaces, transparent lenses, and G-buffer resolve.
#include "grid.glsl"
#ifdef TILED
#include "tile.glsl"
#endif
layout(binding=5) uniform samplerCube reflection;
layout(binding=6) uniform samplerCube irradiance;
layout(binding=7) uniform sampler2D brdf;
layout(binding=8) uniform sampler2DShadow sunDepth;
layout(binding=9) uniform samplerCubeArrayShadow localDepth;
layout(binding=10) uniform sampler2D ssao;
uniform vec3 uSun,uSunColor,uIndirect;
uniform int uMode,uProbe;
#ifdef COVERAGE
// Dedicated probe program, 1x samples only. Each covered opaque pixel has a
// unique owner after the prepass ID test. Zero is reserved for background.
layout(std430,binding=3) writeonly buffer SurfaceAudit {uvec2 surface[];};
#endif
#ifdef DEFERRED
const bool uBlend=false;
const float uGlass=0.;
#else
uniform bool uBlend;
uniform float uGlass;
#endif
uniform bool uShadows,uLocalShadows,uClustered,uAO;
uniform float uAmbient,uAOScale;
uniform mat4 uSunVP;
float sunlight(vec3 n,vec3 world) {
    if(!uShadows) return 1.;
    vec3 pos=world+n*(.0025+.006*(1.-sat(dot(n,uSun))));
    vec3 b=(uSunVP*vec4(pos,1.)).xyz*.5+.5;
    if(any(lessThan(b,vec3(0.))) || any(greaterThan(b,vec3(1.)))) return 1.;
    b.z-=.000065;
    vec2 texel=1./vec2(textureSize(sunDepth,0));
    float sum=0.;
    for(int x=-1;x<=1;x++) for(int y=-1;y<=1;y++)
        sum+=texture(sunDepth,b+vec3(vec2(x,y)*texel*1.33,0.));
    return sum/9.;
}
#include "sun.glsl"
vec3 fresnel(float cosine,vec3 F0) {
    float x=1.-cosine;
    return F0+(1.-F0)*(x*x*x*x*x);
}
// Cook-Torrance with GGX NDF and height-correlated Smith visibility.
vec3 evaluate(vec3 n,vec3 v,vec3 l,vec3 diffuse,vec3 F0,float a2,float nv) {
    float nl=sat(dot(n,l));
    vec3 h=normalize(v+l);
    float nh=sat(dot(n,h));
    vec3 F=fresnel(sat(dot(v,h)),F0);
    float denominator=nh*nh*(a2-1.)+1.;
    float D=a2/max(PI*denominator*denominator,1.e-8);
    float visibility=.5/max(nl*sqrt(nv*nv*(1.-a2)+a2)+nv*sqrt(nl*nl*(1.-a2)+a2),1.e-5);
    return ((1.-F)*diffuse/PI + F*D*visibility)*nl;
}

// The list lookup must use the same XY as position reconstruction. In particular,
// a sample can fall on the other side of a fractional cluster boundary.
#ifdef UNIFORM_4X
uniform vec2 uCentroid;
#endif
vec2 shadingPoint() {
#ifdef PER_SAMPLE
    return floor(gl_FragCoord.xy)+gl_SamplePosition;
#elif defined(UNIFORM_4X)
    return floor(gl_FragCoord.xy)+uCentroid;
#else
    return gl_FragCoord.xy;
#endif
}
vec4 illuminate(vec3 world,vec4 base,vec3 n,vec3 geo,float rough,float metal,
                float occlusion,vec3 emit,float floorFade) {
    vec3 v=normalize(uEye-world);
    float nv=max(.0001,dot(n,v));
    vec3 diffuse=base.rgb*(1.-metal);
    vec3 F0=mix(vec3(.04),base.rgb,metal);
    float a2=rough*rough*rough*rough;
    vec2 uv=shadingPoint()/uViewport;
    float z=-(uView*vec4(world,1.)).z;
    uvec3 c=clusterAt(uv,z);
#ifdef TILED
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    ivec2 tile=tileAt(pixel);
    uint cell=uint(tile.x+tileGrid().x*tile.y);
    vec2 band=intervals[cell];
    // The prepass cannot bound glass. Transparent fragments keep exact forward lighting.
    bool guard=uGlass>0.||uBlend||z<band.x||z>band.y;
    uint count=counts[cell];
    bool useList=!guard&&count<=limit;
#elif defined(COMPACT)
    uint entry=cellInfo[flatID(c)];
    bool guard=entry==0xffffffffu;
    uint cell=guard?0u:entry&65535u;
    uint count=entry>>16u;
    bool useList=count<=limit;
#elif defined(OCCUPIED)
    uint cell=flatID(c);
    Span span=spans[cell];
    vec3 testPos=vec3(shadingPoint(),z);
    // A centre may extrapolate past the samples at an edge. Use the complete
    // light list rather than relying on any bound the fragment did not satisfy.
    bool guard=uGlass>0.||uBlend||span.high.w<.5||any(lessThan(testPos,span.low.xyz))||
                any(greaterThan(testPos,span.high.xyz));
    uint count=counts[cell];
    bool useList=!guard&&count<=limit;
#else
    bool guard=false;
    uint cell=flatID(c);
    uint count=uClustered?counts[cell]:uint(uLightCount);
    bool useList=uClustered&&count<=limit;
#endif
    uint entries=useList?count:uint(uLightCount);
    vec3 layerTint;
    float width,contact;
    float sunVis=sunLighting(geo,world,z,layerTint,width,contact);
    if(uDebugSun==1)return vec4(layerTint*(.18+.82*sunVis)*(.58+.42*sat(dot(geo,uSun))),1.);
    if(uDebugSun==2)return vec4(mix(vec3(.007,.015,.045),vec3(1.,.31,.04),sat(width/.10)),1.);
    if(uDebugSun==3)return vec4(mix(vec3(.006,.017,.035),vec3(.98,.41,.08),contact),1.);
    vec3 radiance=sunVis*uSunColor*evaluate(n,v,uSun,diffuse,F0,a2,nv);
    vec3 local=vec3(0.);
    float probe=-1.,reach=0.;
#ifdef COVERAGE
    uint inside=0u,oriented=0u;
#endif
    for(uint j=0u;j<entries;j++){
        uint k=useList?lightIDs[cell*limit+j]:j;
        vec4 light=lights[k].sphere;
        vec3 delta=light.xyz-world;
        float r2=dot(delta,delta);
        float falloff=r2/(light.w*light.w);
#ifdef COVERAGE
        inside+=uint(falloff<1.);
#endif
        if(falloff>=1. || dot(n,delta)<=0.) continue;
#ifdef COVERAGE
        oriented++;
#endif
        vec3 l=delta*inversesqrt(max(r2,1.e-7));
        float smoothFade=1.-falloff*falloff;
        float power=smoothFade*smoothFade/(.07+r2);
        vec4 energy=lights[k].energy;
        if(uLocalShadows&&energy.w>=0.) {
            float d=sqrt(r2);
            float bias=.014+.019*(1.-sat(dot(l,n)));
            float visibility=texture(localDepth,vec4(-delta,energy.w),(d-bias)/light.w);
            if(uMode==9 && int(energy.w)==uProbe) { probe=visibility;reach=sqrt(1.-falloff); }
            power*=visibility;
        }
        local+=energy.rgb*power*evaluate(n,v,l,diffuse,F0,a2,nv);
    }
#ifdef COVERAGE
    if(uGlass<=0. && !uBlend) {
        uint at=uint(gl_FragCoord.x)+uint(gl_FragCoord.y)*uint(uViewport.x);
        surface[at]=uvec2((cell+1u)|(z<1.?0x80000000u:0u)|(guard?0x40000000u:0u),inside|(oriented<<16));
    }
#endif
    float ao=occlusion;
    if(uAO) ao*=clamp(1.-(1.-texture(ssao,uv).r)*uAOScale,.035,1.);
    vec3 F=F0+(max(vec3(1.-rough),F0)-F0)*pow(1.-nv,5.);
    vec2 split=texture(brdf,vec2(nv,rough)).rg;
    vec3 spec=textureLod(reflection,reflect(-v,n),rough*7.).rgb*(F0*split.x+split.y);
    vec3 indirect=texture(irradiance,n).rgb*diffuse*(1.-F);
    vec3 ambient=(indirect+spec)*uIndirect*uAmbient*ao;
    vec3 lit=radiance+local+ambient+emit;
    if(floorFade>=0.)lit=mix(lit*.64,vec3(.013,.022,.036),floorFade);
    float alpha=uBlend?base.a:1.;
    if(uGlass>0.) {
        // Thin tinted lens over the opaque frame. This is a reflection/transmission
        // approximation, without ray-traced refraction through the lens.
        alpha=clamp(.42+.53*F.r,.25,.95);
        lit=spec*uAmbient*1.6/alpha+(.08*indirect+radiance*.16+local*.12)*vec3(.56,.81,1.);
    }
    if(uMode==1){
        // Use the same calibrated scale as the HUD. Magenta marks the exact fallback.
        float vLight=sat(log2(float(count)*.25+1.)/log2(17.));
        vec3 heat=mix(vec3(.004,.012,.065),vec3(.015,.57,.67),smoothstep(.0,.41,vLight));
        heat=mix(heat,vec3(1.,.33,.015),smoothstep(.4,.85,vLight));
#ifdef TILED
        ivec2 rel=pixel-tileBegin(tile);
        float line=float(min(rel.x,rel.y)>0);
#else
        vec2 xy=fract(uv*vec2(grid.xy));
        float line=step(.85,min(xy.x*uViewport.x/float(grid.x),xy.y*uViewport.y/float(grid.y)));
#endif
        heat=mix(heat,vec3(.98,.035,.014),smoothstep(.77,1.,vLight));
        if(guard)heat=vec3(.63,.28,.99);
        lit=(count>limit&&!guard?vec3(1,0,.65):heat)*(.49+.7*base.r)*(.46+.54*line);
    }
    if(uMode==2) lit=(.48+.44*cos(6.283185*(vec3(.03,.48,.71)+float(c.z)*.097)))*(.62+base.g*.43);
    if(uMode==3) lit=n*.5+.5;
    if(uMode==4) lit=vec3(sunVis)*(.18+.82*sat(dot(n,uSun)));
    if(uMode==5) lit=vec3(ao);
    if(uMode==6) lit=base.rgb;
    if(uMode==7) lit=local;
    if(uMode==8) lit=vec3(metal,rough,0.);
    if(uMode==9) {
        vec3 tint=mix(vec3(.024,.205,.34),vec3(1.,.591,.145),max(0.,probe));
        lit=probe<0. ? vec3(.008,.014,.026)+base.rgb*.07 : tint*reach*(.6+.4*base.g);
    }
    return vec4(clamp(lit,0.,500.),alpha);
}
