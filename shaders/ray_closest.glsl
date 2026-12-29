struct Closest { int instance,face;vec3 uvDistance; };
Closest traceClosest(vec3 origin,vec3 direction,uint owner,float limit){
    Closest best=Closest(-1,-1,vec3(0,0,limit));
    vec3 inv=inverseDir(direction);
    int top=0;
    while(top<uTopCount){
        int index=0;
#ifndef REFERENCE_BVH
        if(uTopCount==1)top=1;
        else
#endif
        {
            RayBox outer=tlas[top];
            bool leaf=outer.lo.w>=0.;
            bool touch=crosses(outer,origin,inv,best.uvDistance.z);
            top=(!touch&&!leaf)?int(outer.hi.w):top+1;
            if(!leaf||!touch)continue;
            index=int(outer.lo.w);
        }
        Obj obj=objects[index];
        vec3 o=(obj.toLocal*vec4(origin,1.)).xyz;
        vec3 d=mat3(obj.toLocal)*direction;
        vec3 localInverse=inverseDir(d);
        uint j=obj.range.x;
        while(j<obj.range.y){
            RayBox node=blas[j];
            bool endNode=node.lo.w>=0.;
            bool inside=crosses(node,o,localInverse,best.uvDistance.z);
            j=(!inside&&!endNode)?uint(node.hi.w):j+1u;
            if(!inside||!endNode)continue;
            for(int k=0;k<int(node.hi.w);++k){
                int face=int(node.lo.w)+k;
                Triangle t=faces[face];
                vec3 hit;
                if(obj.range.z+uint(t.p.w)!=owner&&triangleHit(t,o,d,best.uvDistance.z,hit))
                    best=Closest(index,face,hit);
            }
        }
    }
    return best;
}
