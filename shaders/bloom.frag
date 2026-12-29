in vec2 uv;
out vec4 result;
layout(binding=0) uniform sampler2D source;
uniform int stage;
void main(){
    vec2 px=1./vec2(textureSize(source,0));
    vec3 color=vec3(0);
    if(stage==2){
        for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++){
            float weight=float((2-abs(x))*(2-abs(y)))/16.;
            color+=texture(source,uv+vec2(x,y)*px).rgb*weight;
        }
        color*=.73;
    }else{
        for(int y=-1;y<=1;y+=2) for(int x=-1;x<=1;x+=2)
            color+=texture(source,uv+vec2(x,y)*px*.5).rgb*.25;
        if(stage==0) {
            float m=max(color.r,max(color.g,color.b));
            color=clamp(color,0.,22.)*smoothstep(.55,1.65,m);
        }
    }
    result=vec4(color,1);
}
