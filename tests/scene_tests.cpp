#include "../src/validation.hpp"
#include <nlohmann/json.hpp>

namespace atria {
namespace {
using json=nlohmann::json;
using Image=vector<uint8_t>;
fs::path uniqueDirectory(const fs::path& out) {
    auto n=std::chrono::system_clock::now().time_since_epoch().count();
    auto dir=out/("run-"+std::to_string(n));
    require(fs::create_directories(dir),"Unable to create test directory");
    return dir;
}
void writeFile(const fs::path& path,const string& text) {
    std::ofstream file(path,std::ios::binary);
    file<<text<<'\n';file.close();
    require(file.good(),"Failed to write fixture");
}
template<class Function>
void expectFailure(Function f,const string& description) {
    try {f();}
    catch(const std::exception& ex) {
        info("Rejected ",description," | ",ex.what());
        return;
    }
    throw std::runtime_error("Expected rejection: "+description);
}
void verifyTransform() {
    // Independent corner enumeration and tangent orthogonality are sensitive to
    // mirrored, nonuniform scale, rotation order and incorrect matrix inverses.
    Model shape;
    shape.bounds={{-3,-1,0},{2,4,5}};
    Instance instance;
    instance.scale={-3,2,.4f};instance.position={2,1,-2};
    instance.rotation={17,-94,12};instance.spin={0,4,0};
    Placement item(instance,shape,1);
    require(item.mirrored,"Negative determinant");
    require(glm::length(vec3(item.transform*vec4(0,0,0,1))-instance.position)<1.e-6f,"Translation");
    auto t=mat3(item.transform)*vec3(1,2,3);
    auto n=item.normal*vec3(2,-1,0);
    require(std::abs(glm::dot(glm::normalize(t),glm::normalize(n)))<1.e-5f,"Transformed normal not perpendicular");
    Box manual;
    for(int i=0;i<8;i++) {
        auto l=shape.bounds.lo,h=shape.bounds.hi;
        vec3 p=vec3(item.transform*vec4(i&1?h.x:l.x,i&2?h.y:l.y,i&4?h.z:l.z,1));
        manual.lo=glm::min(manual.lo,p);manual.hi=glm::max(manual.hi,p);
    }
    require(glm::length(manual.lo-item.bounds.lo)<1.e-5f&&glm::length(manual.hi-item.bounds.hi)<1.e-5f,"World bounds");
    require(item.bounds.touches(vec4(manual.hi,.01f))&&!item.bounds.touches(vec4(manual.hi+vec3(1),1)),"Light vs box");
    instance.rotation={0,0,0};instance.spin={0,90,0};
    require(glm::distance(vec3(instance.transform(1)*vec4(1,0,0,1)),instance.position+vec3(0,0,3))<1.e-5f,"Degrees / second");
}
} // namespace

void testSceneFiles(const fs::path& out) {
    verifyTransform();
    auto temp=uniqueDirectory(out);
    auto one=temp/pathFromUTF8("场景一.json");
    auto file=temp/"test.json";
    auto base=json::parse(readFile(root/"scenes"/"duet.json"));
    base["models"][1]["path"]="FlightHelmet/./FlightHelmet.gltf";
    writeFile(one,base.dump());
    auto single=loadGallery(one);
    auto& p=single.scenes.at(0);
    require(single.scenes.size()==1&&p.models.size()==5&&p.models[0].source==p.models[1].source,"Alias resolution");
    require(p.models[0].scale!=p.models[1].scale&&p.models[0].rotation!=p.models[1].rotation,"Independent transforms");
    require(p.pointLights.size()==30&&p.lights==30&&p.keys.size()>=2,"Duet authored lights / track");
    json simple={{"name","EmptyLighting"},{"models",json::array({json{{"path","builtin:ground"}}})}};
    json manifest={{"version",2},{"startup","Duet"},{"scenes",json::array({simple,utf8(one.filename())})}};
    for(int k=0;k<6;++k) {
        auto item=simple;item["name"]="Fixture"+std::to_string(k);
        manifest.at("scenes").push_back(item);
    }
    writeFile(file,manifest.dump());
    auto gallery=loadGallery(file);
    require(gallery.start==1&&gallery.scenes.size()==8&&gallery.scenes[0].lights==0,"Arbitrary scene ordering and count");
    writeFile(file,R"([{"name":"Afterglow","model":"Sponza","lights":513},{"name":"Flight","model":"FlightHelmet"},{"name":"Alloy","model":"Spheres"}])");
    auto old=loadGallery(file);
    require(old.scenes.size()==3&&old.scenes.at(0).lights==513&&old.scenes.at(1).models.size()==2
        &&old.scenes.at(2).models.at(0).source=="builtin:spheres","Legacy single-model gallery");
    Settings exported;exported.select(0,p);
    exported.camera.firstSlice=1.25f;
    exported.sunGain=.5f;exported.lightGain=1.125f;exported.sunTurn=17;
    exported.models[0].spin={0,1,0};exported.models[0].visible=false;
    exported.pointLights[2].marker=Marker::Hidden;
    const auto copy=temp/"standalone.json";
    exportPreset(exported,copy);
    auto back=loadGallery(copy).scenes.at(0);
    require(!back.models[0].visible&&back.models[0].spin==exported.models[0].spin&&
        back.pointLights[2].marker==Marker::Hidden&&back.keys.size()==p.keys.size()&&
        back.camera.firstSlice==1.25f&&back.camera.nearClip==p.camera.nearClip&&back.camera.farClip==p.camera.farClip&&
        back.sunColor==p.sunColor*.5f&&back.pointLights[0].intensity==p.pointLights[0].intensity*exported.lightGain&&
        back.sun!=p.sun&&back.label==p.label,"Standalone export round-trip");
    expectFailure([&]{exportPreset(exported,copy);},"overwriting an export");
    auto rejects=0;
    auto reject=[&](const json& doc,const string& reason){
        writeFile(file,doc.dump());expectFailure([&]{loadGallery(file);},reason);++rejects;
    };
    auto invalid=[&](const char* pointer,auto value){
        auto m=base;m[json::json_pointer(pointer)]=value;reject(m,pointer);
    };
    invalid("/models",json::array());invalid("/models/0/path","../shaders/scene.vert");
    invalid("/models/0/path","missing.gltf");invalid("/models/0/path","studio_small_08_1k.hdr");
    invalid("/models/0/position",json::array({0,1}));invalid("/models/1/scale",json::array({1,0,1}));
    invalid("/models/0/rotaion",12);invalid("/models/2/visible",42);
    invalid("/pointLights/0/radius",0);invalid("/pointLights/2/color",json::array({1,-1,1}));
    invalid("/pointLights/0/marker","glow");invalid("/lights",maxLights+1);
    auto manualOnly=base;manualOnly.erase("generator");manualOnly["lights"]=31;
    reject(manualOnly,"light count without a generator");invalid("/shadowBudget",maxLocalShadows+1);
    invalid("/firstSlice",.02);invalid("/firstSlice",64);
    invalid("/near",100);invalid("/far",.02);invalid("/fov",180);invalid("/eye",base["look"]);
    invalid("/sun",json::array({0,0,0}));invalid("/generator/type","random");
    invalid("/name","../unwanted");invalid("/environment","absent.hdr");invalid("/tour/1/at",0);
    reject(json::array({simple,simple}),"duplicate identifier");
    auto wrong=manifest;wrong["startup"]="Missing";reject(wrong,"wrong startup");
    wrong=manifest;wrong["version"]=3;reject(wrong,"wrong version");
    writeFile(file,"{broken");expectFailure([&]{loadGallery(file);},"broken JSON");
    require(json::parse(readFile(one))==base,"Source scene was modified");
    info("PASS transforms, independent bounds, compatibility, export and ",rejects+2," rejection cases");
}

void testInstances(Renderer& r,const fs::path& out) {
    auto temp=uniqueDirectory(out);
    auto g=loadGallery(root/"scenes"/"duet.json");
    Settings s;s.select(0,g.scenes.at(0));
    // Retain the 1.1 full-cube regression baseline. The shadow suite covers face caching.
    s.faceCache=false;
    const Settings original=s;
    constexpr int w=640,h=360;
    std::ofstream csv(out/"instances.csv");
    require(csv.good(),"Cannot write instances.csv");
    csv<<"operation,instances,resources,textures,transparent_draws,shadow_cubes,redrawn_faces,sun_changed,shadow_ms,frame_ms\n";
    auto frame=[&](const string& tag) {
        r.render(s,w,h,true);
        csv<<tag<<','<<r.items.size()<<','<<r.sceneResources<<','<<r.textureCount<<','<<r.glassDraws<<','
           <<r.activeCubes<<','<<r.redrawnFaces<<','<<r.sunRebuilt<<','<<r.timer.latest.ms[0]<<','<<r.timer.latest.total()<<std::endl;
        info(tag," | draws ",r.drawCalls," glass ",r.glassDraws," point faces ",r.redrawnFaces," sun ",r.sunRebuilt);
        return readPixels(r.targets.output);
    };
    auto compareFull=[&](const Image& cached) {
        r.invalidateShadows();
        r.render(s,w,h,true);
        require(readPixels(r.targets.output)==cached,"Cached and fully rebuilt shadows diverged");
    };
    auto first=frame("initial");
    require(r.items.size()==5&&r.sceneResources==3&&r.glassDraws==2&&r.textureCount==84,"Scene counts");
    require(r.items[0].model==r.items[1].model&&r.items[2].model==r.items[3].model,"Duplicated GPU resources");
    const auto* helmet=r.items[0].model;
    require(helmet->vao.id&&helmet->vertices.id&&helmet->elements.id&&helmet->images.size()==15,"Flight mesh and maps");
    require(r.items[0].bounds.lo!=r.items[1].bounds.lo&&r.items[0].transform!=r.items[1].transform,"Overwritten instance");
    require(r.transparent.size()==2&&r.transparent[0].depth>r.transparent[1].depth,"Transparent order");
    require(r.activeCubes==2&&r.redrawnFaces==12&&r.sunRebuilt,"Cold shadow maps");
    // The prepass marks each depth winner, excluding the lenses. The separate
    // coverage probe cross-checks the primitive target against fragments.
    vector<Uint> ds(w*h);
    glGetTextureImage(r.targets.hdr.depth,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,
                      GLsizei(ds.size()*sizeof(Uint)),ds.data());
    size_t claimed=0,errors=0;
    for(auto pixel:ds) {
        bool covered=(pixel>>8)!=0xffffffu;
        claimed+=covered;errors+=(pixel&255u)!=Uint(covered);
    }
    info("Depth prepass: ",claimed," covered samples, ",errors," ownership errors");
    require(claimed>w*h/4&&errors==0,"Depth prepass / shading coverage");
    auto second=frame("repeat");
    require(first==second&&!r.sunRebuilt&&r.redrawnFaces==0,"Static frame");
    s.pointLights.at(0).color.x=.33f;s.pointLights[0].intensity*=.3f;
    auto dim=frame("radiance");
    require(dim!=first&&!r.sunRebuilt&&r.redrawnFaces==0,"Radiance should reuse depths");
    s.camera.eye.z+=.35f;
    auto moved=frame("camera");
    require(moved!=dim&&!r.sunRebuilt&&r.redrawnFaces==0,"Camera should reuse depths");
    s.pointLights.at(0).position.x+=.2f;
    auto lamp=frame("move_light");
    require(!r.sunRebuilt&&r.redrawnFaces==6,"Moving one light");
    compareFull(lamp);
    s.pointLights.at(1).radius-=.1f;
    auto resized=frame("radius");
    require(!r.sunRebuilt&&r.redrawnFaces==6,"Changing radius");
    compareFull(resized);
    s.models.at(0).position={7.8f,.7f,.55f};
    auto left=frame("leave_light_and_view");
    require(r.glassDraws==1&&r.redrawnFaces==12&&r.sunRebuilt,"Offscreen culling / leaving a light");
    compareFull(left);
    s.models[0].position.x+=.2f;
    auto offscreen=frame("move_offscreen");
    require(r.glassDraws==1&&r.redrawnFaces==6&&r.sunRebuilt,"Screen-space culling affected shadows");
    compareFull(offscreen);
    s.models[0].castsShadow=false;
    frame("disable_casting");
    require(r.redrawnFaces==6&&r.sunRebuilt,"Removing a caster");
    s.models[0].position=original.models[0].position;
    auto noCast=frame("move_non_caster");
    require(r.glassDraws==2&&!r.redrawnFaces&&!r.sunRebuilt,"Moving a non-caster");
    compareFull(noCast);
    s.models[0].visible=false;
    auto hidden=frame("hide_one");
    require(r.glassDraws==1&&r.items.size()==4&&r.items[0].model==helmet&&hidden!=noCast&&!r.sunRebuilt,"Hide one instance");
    s.models[1].visible=false;
    frame("hide_both");
    require(!r.glassDraws&&r.sceneResources==2&&r.textureCount==69,"Hide both lenses");
    s=original;
    s.models[0].scale={-2.6f,2.3f,2.4f};s.models[0].spin={2,25,-4};s.time=.5f;
    s.camera.nearClip=.18f;s.camera.farClip=50;s.camera.fov=37;
    auto mirrored=frame("mirror_and_spin");
    require(r.items[0].mirrored&&r.glassDraws==2&&mirrored!=first&&r.items[0].model==helmet,"Mirrored instance");
    compareFull(mirrored);
    s.time+=.1f;
    auto spin=frame("advance_spin");
    require(spin!=mirrored&&r.sunRebuilt&&r.redrawnFaces==12,"Animated transform");
    compareFull(spin);
    validateConfigured(r,out,s);
    s=original;
    s.shadowBudget=0;frame("budget_zero");
    require(!r.activeCubes&&!r.redrawnFaces,"Zero shadow budget");
    s.shadowBudget=4;s.pointLights.at(2).castsShadow=true;s.pointLights.at(3).castsShadow=true;
    r.invalidateShadows();auto four=frame("budget_four");
    require(r.activeCubes==4&&r.redrawnFaces==24,"Four shadow cubes");
    compareFull(four);
    s.pointLights[0].castsShadow=false;s.shadowBudget=2;
    auto reassign=frame("reassign");
    require(r.lightData.at(0).energy.w==-1&&r.lightData.at(1).energy.w==0&&r.lightData.at(2).energy.w==1&&
            r.activeCubes==2&&r.redrawnFaces==12,"Shadow slot transfer");
    compareFull(reassign);

    s=original;
    s.models[0].rotation.y+=13;s.pointLights[0].intensity*=.85f;s.camera.look.y+=.07f;
    auto edited=frame("edited");
    require(edited!=first,"Edit had no effect");
    const auto oldCount=r.presets.size();
    auto configBefore=r.configPath;
    auto bad=temp/"invalid.json";writeFile(bad,R"({"name":"Broken","models":[]})");
    expectFailure([&]{r.reloadScenes(s,bad);},"invalid live reload");
    // This document parses and uploads the first scene. The second uses
    // a model as a panorama, forcing the GPU staging path to roll back.
    auto malformed=json::parse(readFile(root/"scenes"/"duet.json"));
    malformed["environment"]="FlightHelmet/FlightHelmet.gltf";
    auto valid=json::parse(readFile(root/"scenes"/"helmet.json"));
    writeFile(bad,json::array({valid,malformed}).dump());
    expectFailure([&]{r.reloadScenes(s,bad);},"undecodable environment during reload");
    require(r.configPath==configBefore,"Reload changed the active source on failure");
    auto retained=frame("reload_rejected");
    require(r.presets.size()==oldCount&&retained==edited&&r.items[0].model==helmet&&!r.redrawnFaces&&!r.sunRebuilt,
            "Failed reload destroyed live scene");
    auto standalone=temp/pathFromUTF8("独立场景.json");
    exportPreset(s,standalone);
    r.reloadScenes(s,standalone);
    require(r.configPath==standalone,"Committed file path was lost");
    auto restored=frame("export_reload");
    if(restored!=edited) {
        int changed=0,error=0;
        for(size_t i=0;i<edited.size();i++){
            changed+=edited[i]!=restored[i];
            error=std::max(error,std::abs(int(edited[i])-int(restored[i])));
        }
        info("Export changed ",changed," channel values, maximum ",error," | direction delta ",glm::length(original.sun-s.sun));
        savePng(out/"edited.png",w,h,edited);savePng(out/"reloaded.png",w,h,restored);
    }
    require(r.presets.size()==1&&s.scene==0&&r.sceneResources==3&&restored==edited,"Image changed after standalone export/reload");
    checkGL("Instance suite");
    require(!glErrors,"OpenGL errors in instance suite");
    info("PASS resource sharing, clipping, depth, transparency, shadows, motion, edit and reload");
}
} // namespace atria
