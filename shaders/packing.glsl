// L1 projection and an octahedral fold. Choose +1 at 0 to keep the -Z pole.
vec2 nonzeroSign(vec2 v) {return mix(vec2(-1.),vec2(1.),greaterThanEqual(v,vec2(0.)));}
vec2 encodeNormal(vec3 n) {
    n/=max(abs(n.x)+abs(n.y)+abs(n.z),1.e-20);
    if(n.z<0.) n.xy=(1.-abs(n.yx))*nonzeroSign(n.xy);
    return n.xy*.5+.5;
}
vec3 decodeNormal(vec2 p) {
    vec2 v=p*2.-1.;
    vec3 n=vec3(v,1.-abs(v.x)-abs(v.y));
    n.xy-=nonzeroSign(n.xy)*max(0.,-n.z);
    return normalize(n);
}
uniform bool uPacked;
