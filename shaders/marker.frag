in vec3 tint;
in vec2 p;
flat in int light;
uniform float uTime;
uniform bool uTemporal;
flat in int kind;
out vec4 result;
float hash(vec2 v){
    vec3 p3=fract(v.xyx*vec3(.1031,.103,.0973));
    p3+=dot(p3,p3.yzx+33.33);
    return fract((p3.x+p3.y)*p3.z);
}
float valueNoise(vec2 v){
    vec2 f=fract(v); vec2 i=floor(v);
    f=f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),
               mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x),f.y);
}
void main(){
    float r=length(p);
    if(r>1.) discard;
    if(kind==2) {
        float t=uTime*2.6+float(light)*4.;
        float y=p.y+.51;
        vec2 q=p*vec2(5.3,2.76)-vec2(0,t);
        float turbulence=valueNoise(q)*.65+valueNoise(q*2.75)*.35;
        float x=p.x+.12*sin(t+8.*y)*y+.22*(turbulence-.5);
        float a=abs(x)*1.68+max(0.,y)*.77+(turbulence-.5)*.78;
        float hot=(1.-smoothstep(.42,.92,a))*smoothstep(-.12,.1,y);
        float glow=exp(-r*r*4.)*.15;
        result=vec4(tint*vec3(1.,.68,.33)*(glow+hot*.84)+vec3(5.5,1.92,.14)*hot*hot,0);
    } else if(kind==0) discard;
    else {
        float intensity=1.-smoothstep(.042,.21,r);
        result=vec4(tint*(intensity*6.+exp(-r*5.)*.42),0);
    }
    if(uTemporal)result.a=clamp(max(result.r,max(result.g,result.b))*1.8,0.,1.);
}
