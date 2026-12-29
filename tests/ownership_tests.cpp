#include "../src/validation.hpp"
#include "../src/msaa_read.hpp"

namespace atria {
namespace {
// All geometry uses the same depth. A rejected blue triangle spans the viewport.
// Red owns the left half. A green triangle covers the full viewport behind red.
// The second instance is black, so an instance ID collision is also visible.
void makeFixture(Model& m) {
    const vec3 positions[]={
        {-10,-10,0},{10,-10,0},{0,10,0},{0,-10,0},
        {12,12,0},{14,12,0},{12,14,0}
    };
    vector<Vertex> vertices;
    for(auto p:positions)vertices.push_back({p,{0,0,1},{1,0,0,1},{0,0}});
    // The offscreen triangle before the green one also tests local primitive numbering.
    const Uint indices[]={0,1,2,0,3,2,4,5,6,0,1,2};
    m.triangles=4;m.bounds={{-10,-10,0},{14,14,0}};
    m.materials.resize(3);
    m.materials[0].color={0,0,1,0};m.materials[0].cutoff=.5f;
    m.materials[1].color={1,0,0,1};m.materials[2].color={0,1,0,1};
    for(Uint i=0;i<3;++i)m.batches.push_back({3*i,i==2?6:3,i,m.bounds.lo,m.bounds.hi});
    buffer(m.vertices,vertices.size()*sizeof(Vertex),vertices.data(),GL_STATIC_DRAW);
    buffer(m.elements,sizeof(indices),indices,GL_STATIC_DRAW);
    glCreateVertexArrays(1,&m.vao.id);
    glVertexArrayVertexBuffer(m.vao,0,m.vertices,0,sizeof(Vertex));
    glVertexArrayElementBuffer(m.vao,m.elements);
    auto bind=[&](GLuint i,int n,GLuint offset) {
        glEnableVertexArrayAttrib(m.vao,i);
        glVertexArrayAttribFormat(m.vao,i,n,GL_FLOAT,GL_FALSE,offset);
        glVertexArrayAttribBinding(m.vao,i,0);
    };
    bind(0,3,offsetof(Vertex,p));bind(1,3,offsetof(Vertex,n));
    bind(2,4,offsetof(Vertex,t));bind(3,2,offsetof(Vertex,uv));
    checkGL("Depth ownership fixture");
}
} // namespace
void testOwnership(Renderer& r,const fs::path& out) {
    require(r.sampleOwnership,"Sample ownership must be enabled");
    constexpr int w=129,h=81;
    const string key="fixture:equal_depth";
    makeFixture(r.cache.models[key]);
    Settings s;s.select(0,loadGallery(root/"scenes"/"alloy.json").scenes.at(0));
    s.camera.eye={0,0,1};s.camera.look={0,0,0};s.camera.fov=90;
    s.markers=s.ssao=s.shadows=s.localShadows=s.ibl=false;s.lights=0;s.viewMode=6;
    s.models.resize(2);
    for(auto& m:s.models){m=Instance{};m.source=key;}
    s.models[1].tint=vec3(0);
    std::ofstream csv(out/"ownership.csv");
    csv<<"path,samples,bytes_per_material,width,height,red,green,mixed,center_red,invalid,lighting,samples_checked,bad_samples\n";
    SampleReader reader;
    int cases=0;
    for(int aa:{1,4})for(int k=0;k<(aa==1?5:9);++k){
        s.samples=aa;s.path=k<3?RenderPath(k):RenderPath::Deferred;s.packed=k>=4&&k%2==0;
        s.rate=k<5?MsaaLighting::Full:k<7?MsaaLighting::Shared:MsaaLighting::Adaptive;
        r.render(s,w,h,true);
        vector<vec4> pixels(w*h);
        glGetTextureImage(r.targets.hdr.color,0,GL_RGBA,GL_FLOAT,w*h*sizeof(vec4),pixels.data());
        vector<Uint> owner(w*h);
        int minLeft=0,maxLeft=aa;
        size_t lanes=0,bad=0;
        if(aa==1) {
            glGetTextureImage(r.targets.owner.color,0,GL_RED_INTEGER,GL_UNSIGNED_INT,w*h*sizeof(Uint),owner.data());
        } else {
            auto samples=reader.read(r,s);
            r.targets.owner.bind();maxLeft=0;
            for(int i=0;i<aa;++i) {
                float xy[2]={};glGetMultisamplefv(GL_SAMPLE_POSITION,i,xy);
                minLeft+=xy[0]<.5f;maxLeft+=xy[0]<=.5f;
                for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                    const auto& p=samples[x+y*w][i];
                    bool left=p.owner==2u;
                    // RGBA16F: 1 is 0x3c00. Require the right color in the right
                    // physical sample, even if the resolved pixel would be unchanged.
                    bool ok=(left||p.owner==4u)&&p.rg==(left?0x3c00u:0x3c000000u)&&p.blue==0;
                    float position=float(x)+xy[0]-float(w)*.5f;
                    if(position!=0)ok=ok&&(left==(position<0));
                    ++lanes;bad+=!ok;
                }
            }
            glBindFramebuffer(GL_FRAMEBUFFER,0);
        }
        int red=0,green=0,mixed=0,errors=0;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            int i=x+w*y;
            auto p=pixels[i];
            float rCount=p.r*float(aa);
            int low=x<w/2?aa:x>w/2?0:minLeft;
            int high=x<w/2?aa:x>w/2?0:maxLeft;
            bool valid=std::isfinite(p.r+p.g+p.b)&&std::abs(p.r+p.g-1.f)<.0001f&&p.b==0&&
                       rCount>=float(low)&&rCount<=float(high)&&rCount==std::round(rCount);
            if(aa==1)valid=valid&&owner[i]==(p.r==1.f?2u:4u);
            errors+=!valid;
            if(p.r==1.f)++red;else if(p.g==1.f)++green;else ++mixed;
        }
        csv<<pathName(s.path)<<','<<aa<<','<<(s.deferred()?(s.packed?16:32):0)<<','<<w<<','<<h<<','<<red<<','<<green
           <<','<<mixed<<','<<pixels[w*h/2].r<<','<<errors<<','
           <<(s.deferred()&&aa==4?rateName(s.rate):"standard")<<','<<lanes<<','<<bad<<std::endl;
        checkGL("Ownership readback");
        require(!errors&&!bad&&red&&green,"Bad owner, masked edge or equal-depth tie");
        ++cases;
    }
    require(csv.good()&&!glErrors,"Sample ownership results");
    info("PASS ",cases," equal-depth cutout tests at 1x/4x, overlapping instances, subpixel edge");
}
} // namespace atria
