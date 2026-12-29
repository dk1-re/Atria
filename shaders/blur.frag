in vec2 uv; out vec2 result;
layout(binding=0) uniform sampler2D source;
uniform vec2 delta;
void main(){
    vec2 center=texture(source,uv).rg;
    float sum=center.r,weight=1.;
    for(int i=-3;i<=3;i++){
        if(i==0)continue;
        vec2 p=texture(source,uv+float(i)*delta).rg;
        float w=exp(-float(i*i)*.19-abs(p.g-center.g)*20./max(1.,center.g*.24));
        sum+=p.r*w;weight+=w;
    }
    result=vec2(sum/weight,center.g);
}
