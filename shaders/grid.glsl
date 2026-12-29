struct Light { vec4 sphere; vec4 energy; vec4 view; };
layout(std430,binding=0) readonly buffer AllLights { Light lights[]; };
#ifdef WRITE_GRID
layout(std430,binding=1) writeonly buffer Counts { uint counts[]; };
layout(std430,binding=2) writeonly buffer List { uint lightIDs[]; };
#else
layout(std430,binding=1) readonly buffer Counts { uint counts[]; };
layout(std430,binding=2) readonly buffer List { uint lightIDs[]; };
#endif
#ifdef OCCUPIED
struct Span { vec4 low; vec4 high; };
#ifdef WRITE_BOUNDS
layout(std430,binding=5) writeonly buffer DepthSpans {Span spans[];};
#else
layout(std430,binding=5) readonly buffer DepthSpans {Span spans[];};
#endif
#endif
#ifdef COMPACT
uniform int uSlots;
#ifdef BUILD_ACTIVE
layout(std430,binding=6) buffer Active {uint total;uint activeIDs[];};
layout(std430,binding=7) writeonly buffer Indirection {uint cellInfo[];};
#elif defined(WRITE_GRID)
layout(std430,binding=6) readonly buffer Active {uint total;uint activeIDs[];};
layout(std430,binding=7) writeonly buffer Indirection {uint cellInfo[];};
#else
layout(std430,binding=7) readonly buffer Indirection {uint cellInfo[];};
#endif
#endif
uniform int uLightCount;
uniform float uFirstSlice;
const uvec3 grid=uvec3(GRID_X,GRID_Y,GRID_Z);
const uint limit=uint(LIST_CAPACITY);
uint flatID(uvec3 c) { return c.x+grid.x*(c.y+grid.y*c.z); }
// Both the compute pass and the forward pass use this same partition.
// Zero preserves the original logarithmic distribution over the full depth.
vec2 cellPlanes(uint i) {
    if(uFirstSlice>0.) {
        if(i==0u) return vec2(uClip.x,uFirstSlice);
        vec2 t=vec2(i-1u,i)/float(grid.z-1u);
        return uFirstSlice*pow(vec2(uClip.y/uFirstSlice),t);
    }
    vec2 t=vec2(i,i+1u)/float(grid.z);
    return uClip.x*pow(vec2(uClip.y/uClip.x),t);
}
uvec3 clusterAt(vec2 uv,float z) {
    float slice;
    if(uFirstSlice>0.) {
        slice=z<uFirstSlice?0.:1.+log(z/uFirstSlice)/log(uClip.y/uFirstSlice)*float(grid.z-1u);
    } else {
        slice=log(max(z,uClip.x)/uClip.x)/log(uClip.y/uClip.x)*float(grid.z);
    }
    return min(uvec3(vec3(clamp(uv,0.,1.)*vec2(grid.xy),max(0.,slice))),grid-1u);
}
