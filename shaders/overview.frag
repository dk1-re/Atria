layout(std430,binding=2) readonly buffer Visibility {uint flags[];};
flat in int vBatch;
in vec2 vMap,vQuad;
flat in vec2 vSize;
uniform vec2 uEye,uLook;
uniform int uCount;
uniform float uHalf;
layout(location=0) out vec4 color;
void main(){
    if(vBatch<0){
        vec2 grid=abs(fract(vMap*10.+.5)-.5);
        float axis=1.-smoothstep(.0,.012,min(grid.x,grid.y));
        color=vec4(mix(vec3(.041,.076,.106),vec3(.10,.16,.22),axis),1.);
    }else if(vBatch<uCount){
        uint flag=flags[vBatch];
        vec3 tint=flag==0u?vec3(.235,.32,.41):flag==1u?vec3(.21,.88,.74):vec3(1.,.55,.26);
        vec2 edge=.5*vSize*(1.-abs(vQuad));
        float rim=1.-smoothstep(.001,.003,min(edge.x,edge.y));
        float opacity=vSize.x*vSize.y>.055?.04+.48*rim:.90;
        color=vec4(tint,opacity);
    }else{
        vec2 p=vMap-uEye;
        float d=dot(p,uLook),x=abs(dot(p,vec2(-uLook.y,uLook.x)));
        float edge=(x-d*uHalf)/sqrt(1.+uHalf*uHalf);
        float line=d<0.?0.:1.-smoothstep(.0008,.0023,abs(edge));
        float head=length(p);
        float arrow=1.-smoothstep(.0,.002,max(x-(.031-d)*.41,abs(d-.018)-.013));
        float dotAlpha=1.-smoothstep(.010,.015,head);
        color=vec4(vec3(1.,.92,.72),max(max(dotAlpha,arrow),max(.68*line,edge<0.?.055:0.)));
    }
}
