#include "common.glsl"
layout(binding=0) uniform sampler2D currentFrame;
layout(binding=1) uniform sampler2D zMap;
layout(binding=2) uniform usampler2D ownerMap;
layout(binding=3) uniform sampler2D previousFrame;
layout(binding=4) uniform sampler2D fogMap;
uniform int uAge,uResponse;
uniform float uPan;
uniform bool uHasFog,uStationary;
uniform mat4 uPreviousVP,uFromClip;
uniform int uMoving;
struct RigidMotion { uvec4 range; mat4 fromClip; };
layout(std430,binding=3) readonly buffer MotionTable { RigidMotion moving[]; };
#ifdef TEMPORAL_TILES
layout(local_size_x=8,local_size_y=8) in;
layout(binding=0,rgba16f) writeonly uniform image2D tileColor;
layout(binding=1,rgba8) writeonly uniform image2D tileDiagnostic;
layout(binding=2,rgba16f) writeonly uniform image2D tileVelocity;
shared vec4 neighborhood[100];
vec4 accumulated,diagnostic,velocity;
#define CENTER (vec2(gl_GlobalInvocationID.xy)+.5)
#else
layout(location=0) out vec4 accumulated;
layout(location=1) out vec4 diagnostic;
layout(location=2) out vec4 velocity;
#define CENTER gl_FragCoord.xy
#endif

// Camera-only motion is a single transform. For animated instances the
// primitive that actually won the prepass selects its own rigid transform.
vec4 previousClip(ivec2 pixel,vec4 current){
    if(uMoving>0){
        uint id=texelFetch(ownerMap,pixel,0).r;
        int lo=0,hi=uMoving;
        while(lo<hi){
            int mid=(lo+hi)/2;
            if(moving[mid].range.y<id)lo=mid+1;
            else hi=mid;
        }
        if(lo<uMoving&&id>=moving[lo].range.x)return moving[lo].fromClip*current;
    }
    return uFromClip*current;
}
vec4 surfaceVelocity(ivec2 pixel,vec2 uv,float d){
    vec4 old=previousClip(pixel,vec4(uv*2.-1.,d*2.-1.,1.));
    // The input clip coordinates are homogeneous with current w normalized
    // to one. Recover the expected previous linear depth before rejection.
    if(!(old.w>0.)||any(isnan(old))||any(isinf(old)))return vec4(0.);
    float currentW=uClip.x/((1.-d)+d*(uClip.x/uClip.y));
    vec2 offset=(old.xy/old.w*.5+.5-uv+uJitter)*uViewport;
    return vec4(clamp(offset,vec2(-32768.),vec2(32768.)),min(old.w*currentW,65504.),1.);
}
// Bounded luminance keeps hot emissive samples from dominating the clip box.
// Store linear HDR in the history. Compression only affects the resolve.
vec3 encode(vec3 c){
    if(uResponse>0&&!uStationary)c=sqrt(max(c,vec3(0.)));
    float y=dot(c,vec3(.25,.5,.25));
    return vec3(y,.5*(c.r-c.b),c.g-y)/(1.+y);
}
vec3 decode(vec3 t){
    vec3 v=max(vec3(t.x-t.z+t.y,t.x+t.z,t.x-t.z-t.y)/max(1.-t.x,.0001),0.);
    return uResponse>0&&!uStationary?v*v:v;
}
vec4 fetchCurrent(ivec2 px){
    px=clamp(px,ivec2(0),ivec2(uViewport)-1);
    vec4 value=texelFetch(currentFrame,px,0);
    if(uHasFog){
        vec4 fog=textureLod(fogMap,(vec2(px)+.5)/uViewport,0.);
        value.rgb=value.rgb*fog.a+fog.rgb;
    }
    return value;
}
// Legacy samples discard each depth mismatch. Adaptive samples reconstruct
// the footprint first, then gate the clipped result by depth support. Partial
// subpixel coverage is useful even when the nearest sample changed surface.
vec4 cubic(float f){
    return .5*vec4(-f+2.*f*f-f*f*f,2.-5.*f*f+3.*f*f*f,
                   f+4.*f*f-3.*f*f*f,-f*f+f*f*f);
}
float reproject(vec2 pc,float oldZ,out vec3 color){
    vec2 f=fract(pc-.5);
    ivec2 lower=ivec2(floor(pc-.5));
    vec3 sum=vec3(0.),filtered=vec3(0.);
    vec3 low=vec3(1.e5),high=vec3(0.);
    float keep=0.,wsum=0.,overlap=0.,fringe=0.;
    vec4 kx=cubic(f.x),ky=cubic(f.y);
    for(int y=-1;y<=2;y++)for(int x=-1;x<=2;x++){
        ivec2 p=lower+ivec2(x,y);
        vec4 h=texelFetch(previousFrame,clamp(p,ivec2(0),ivec2(uViewport)-1),0);
        bool same=oldZ==0.?h.a==0.:h.a>0.&&abs(h.a-oldZ)<max(.012,.021*oldZ);
        if(!same&&uResponse==0)continue;
        if(same)fringe+=1.;
        h.rgb=encode(h.rgb);
        float coef=kx[x+1]*ky[y+1];
        filtered+=h.rgb*coef;wsum+=coef;
        if(x<0||x>1||y<0||y>1)continue;
        float w=(x==0?1.-f.x:f.x)*(y==0?1.-f.y:f.y);
        low=min(low,h.rgb);high=max(high,h.rgb);
        sum+=h.rgb*w;keep+=w;
        if(same)overlap+=w;
    }
    color=sum/max(keep,.00001);
    if(keep>.94&&wsum>.8)color=mix(color,clamp(filtered/wsum,low,high),uResponse==0?1.:.91);
    color=decode(color);
    if(uResponse==0)return keep;
    float speed=length(pc-CENTER);
    // Only slow subpixel edges may borrow support from the outer ring.
    float alternate=.65;
    float coverage=(1.-smoothstep(.9,2.2,speed))*smoothstep(.5,2.,fringe)*alternate;
    return max(coverage,smoothstep(0.,.21,overlap));
}
void main(){
#ifdef TEMPORAL_TILES
    // Load the 8x8 block and its one-pixel border once. Partial workgroups
    // participate in the barrier before discarding out-of-image lanes.
    ivec2 base=ivec2(gl_WorkGroupID.xy)*8-1;
    for(int idx=int(gl_LocalInvocationIndex);idx<100;idx+=64){
        vec4 tap=fetchCurrent(base+ivec2(idx%10,idx/10));
        neighborhood[idx]=vec4(encode(tap.rgb),tap.a);
    }
    barrier();
    if(any(greaterThanEqual(ivec2(gl_GlobalInvocationID.xy),ivec2(uViewport))))return;
    int offset=int(gl_LocalInvocationID.y)*10+int(gl_LocalInvocationID.x)+11;
#endif
    ivec2 px=ivec2(CENTER);
    vec2 uv=CENTER/uViewport;
    float d=texelFetch(zMap,px,0).r;
    vec4 mv=d<1.?surfaceVelocity(px,uv,d):vec4(0.);
    velocity=mv;
    float z=d<1.?linearZ(d):0.;
    if(d>=1.){
        // Sky is affected by rotation and FOV, never by camera translation.
        vec3 dir=transpose(mat3(uView))*viewPosition(uv,1.);
        vec4 old=uPreviousVP*vec4(dir,0.);
        vec2 prev=old.xy/max(old.w,1.e-5)*.5+.5;
        mv=vec4((prev-uv+uJitter)*uViewport,0.,float(old.w>0.));
    }
#ifdef TEMPORAL_TILES
    // On the first frame the exact HDR sample is returned. On later frames
    // the encoded centre is already in shared memory along with its opacity.
    vec4 sampleNow=uAge>0?vec4(0.,0.,0.,neighborhood[offset].a):fetchCurrent(px);
#else
    vec4 sampleNow=fetchCurrent(px);
#endif
    vec2 query=CENTER+mv.xy;
    bool valid=uAge>0&&mv.w>.5&&all(greaterThanEqual(query,vec2(0.)))&&all(lessThan(query,uViewport));
    vec3 old=vec3(0.);
    float keep=0.;
    if(uStationary){
        // With identical geometry and camera, alternating coverage is the
        // intended subpixel signal. Depth rejection here would recreate jaggies.
        old=texelFetch(previousFrame,px,0).rgb;
        keep=1.;
    } else if(valid)keep=reproject(query,mv.z,old);
    float weight=0.;
    vec3 color=sampleNow.rgb;
    if(uAge>0){
#ifdef TEMPORAL_TILES
        vec3 center=neighborhood[offset].rgb;
#else
        vec3 center=encode(color);
#endif
        vec3 lo=center,hi=center,mean=center,m2=center*center;
        vec2 j=uJitter*uViewport;
        vec4 kx=cubic(abs(j.x)),ky=cubic(abs(j.y));
        vec3 reconstruction=center*kx.y*ky.y;
        vec3 ax=vec3(0.),ay=vec3(0.);vec2 gradient=vec2(0.);
        vec3 diagA=vec3(0.),diagB=vec3(0.);
        float total=kx.y*ky.y;
        for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
            if(x==0&&y==0)continue;
#ifdef TEMPORAL_TILES
            vec3 v=neighborhood[offset+y*10+x].rgb;
#else
            vec3 v=encode(fetchCurrent(px+ivec2(x,y)).rgb);
#endif
            lo=min(lo,v);hi=max(hi,v);mean+=v;m2+=v*v;
            if(uResponse>0&&!uStationary){
                if(y==0){ax+=v;gradient.x+=v.x*float(x);}
                if(x==0){ay+=v;gradient.y+=v.x*float(y);}
                if(x*y==1)diagA+=v;
                if(x*y==-1)diagB+=v;
            }
            if(!uStationary){
                float k=kx[1+(j.x<0.?-x:x)]*ky[1+(j.y<0.?-y:y)];
                reconstruction+=v*k;total+=k;
            }
        }
        mean/=9.;
        vec3 sigma=sqrt(max(m2/9.-mean*mean,0.));
        float speed=length(mv.xy);
        float motion=uStationary?0.:smoothstep(.04,1.6,speed);
        // Reconstruct at the output pixel centre, tapering the filter at
        // borders. Min/max clipping controls ringing on high contrast edges.
        if(!uStationary){
            vec3 reconstructed=clamp(reconstruction/max(total,.1),lo,hi);
            center=mix(center,reconstructed,.88);
        }
        vec3 span=mix(2.1,1.15,motion)*sigma+.00015;
        lo=min(center,max(lo,mean-span));hi=max(center,min(hi,mean+span));
        vec3 mid=(lo+hi)*.5,extent=(hi-lo)*.5+.0001;
        vec3 ray=encode(old)-mid;
        vec3 norm=abs(ray)/extent;
        vec3 clipped=mid+ray/max(1.,max(norm.r,max(norm.g,norm.b)));
        float diff=abs(center.x-clipped.x)/max(.06,max(center.x,clipped.x));
        float reactive=sat(sampleNow.a);  // remaining opaque contribution
        float trust=uStationary?.93:mix(.66,.48,motion)*(1.-.52*smoothstep(.14,.60,diff));
        if(uResponse>0&&!uStationary){
            float ceiling=.436;
            float conf=1.-.20*smoothstep(.10,.50,diff);
            trust=mix(ceiling,ceiling+.02,motion)*conf;
            // Interpolate a pair of subpixel samples along the local tangent.
            // Reuse the resolve neighbourhood to avoid extra texture traffic.
            float strength=max(abs(gradient.x),abs(gradient.y));
            vec2 stepXY=abs(gradient.yx)*(.64/max(strength,.00001));
            vec3 diagonals=(gradient.x*gradient.y>0.)?diagB:diagA;
            vec3 diffused=mix(mix(center,ax*.5,stepXY.x),mix(ay*.5,diagonals*.5,stepXY.x),stepXY.y);
            float edge=smoothstep(.02,.105,strength);
            float blend=.115;
            center=mix(center,clamp(diffused,lo,hi),blend*uPan*edge);
        }
        weight=min(trust,float(uAge)/float(uAge+1))*smoothstep(.03,.72,keep)*reactive*reactive;
        color=decode(mix(center,clipped,weight));
    }
    accumulated=vec4(min(color,vec3(60000.)),z);
    diagnostic=vec4(.5+.5*mv.xy/(abs(mv.xy)+2.),weight,float(keep>.001));
#ifdef TEMPORAL_TILES
    imageStore(tileColor,px,accumulated);
    imageStore(tileDiagnostic,px,diagnostic);
    imageStore(tileVelocity,px,velocity);
#endif
}
