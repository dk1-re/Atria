#include "scene.hpp"
#include <nlohmann/json.hpp>
#include <set>
#include <cctype>

namespace atria {
string utf8(const fs::path& path) {
    auto bytes=path.generic_u8string();
    return string(reinterpret_cast<const char*>(bytes.data()),bytes.size());
}

// All model, HDR, buffer and image paths share one root. Use the canonical
// relative path as the cache key, including when two JSONs use different aliases.
string assetKey(const string& key) {
    require(!key.empty() && key.find('\0')==string::npos,"Empty or malformed resource name");
    fs::path path=pathFromUTF8(key);
    require(!path.has_root_path(),"Use a path relative to assets/: "+key);
    const auto assets=fs::weakly_canonical(root/"assets");
    const auto full=fs::weakly_canonical(assets/path);
    auto rel=full.lexically_relative(assets);
    require(!rel.empty() && *rel.begin()!=".." && fs::is_regular_file(full),"Missing resource in assets/: "+key);
    return utf8(rel);
}
fs::path assetPath(const string& key) {return root/"assets"/pathFromUTF8(assetKey(key));}

namespace {
using json=nlohmann::ordered_json;
json readObject(const fs::path& path) {
    try {return json::parse(readFile(path));}
    catch(const std::exception& e) {throw std::runtime_error(utf8(path.filename())+" - "+e.what());}
}
float number(const json& j,const char* field,float fallback,float lo,float hi) {
    if(!j.contains(field))return fallback;
    auto& v=j.at(field);
    require(v.is_number(),string(field)+" must be a number");
    float f=v.get<float>();
    require(std::isfinite(f)&&f>=lo&&f<=hi,string(field)+" out of range");
    return f;
}
int integer(const json& j,const char* field,int fallback,int lo,int hi) {
    if(!j.contains(field))return fallback;
    const auto& value=j.at(field);
    require(value.is_number_integer()&&value>=lo&&value<=hi,string(field)+" must be an in-range integer");
    return value.get<int>();
}
vec3 triple(const json& j,const char* field,vec3 fallback,float lo=-1.e5f,float hi=1.e5f) {
    if(!j.contains(field))return fallback;
    const json& a=j.at(field);
    require(a.is_array()&&a.size()==3,string(field)+" requires exactly three components");
    vec3 result;
    for(int i=0;i<3;i++) {
        require(a.at(i).is_number(),string(field)+" requires numbers");
        result[i]=a.at(i).get<float>();
        require(std::isfinite(result[i])&&result[i]>=lo&&result[i]<=hi,string(field)+" component out of range");
    }
    return result;
}
string title(const json& j,const char* key,const string& fallback) {
    string s=j.value(key,fallback);
    require(!s.empty()&&s.size()<=140&&s.find('\0')==string::npos&&s.find("##")==string::npos,
            string("Invalid text for ")+key);
    return s;
}
void fields(const json& j,std::initializer_list<const char*> names) {
    require(j.is_object(),"Expected a JSON object");
    for(auto i=j.begin();i!=j.end();++i)
        require(std::find(names.begin(),names.end(),i.key())!=names.end(),"Unknown field "+i.key());
}
void readCamera(const json& value,Camera& camera) {
    camera.eye=triple(value,"eye",camera.eye);
    camera.look=triple(value,"look",camera.look);
    camera.fov=number(value,"fov",camera.fov,6,149);
    camera.nearClip=number(value,"near",camera.nearClip,.005f,100);
    camera.farClip=number(value,"far",camera.farClip,.01f,10000);
    camera.firstSlice=number(value,"firstSlice",camera.firstSlice,0.f,10000.f);
    require(camera.validSlice(camera.firstSlice),"firstSlice must be 0 or strictly between near and far");
    require(camera.nearClip<camera.farClip &&
            glm::length(glm::cross(camera.look-camera.eye,vec3(0,1,0)))>1.e-4f,
            "Check camera target and near/far planes");
}
Instance readInstance(const json& j,int index) {
    fields(j,{"name","path","position","rotation","scale","visible","castsShadow","tint","spin","motion"});
    Instance m;
    m.name=title(j,"name","Model "+std::to_string(index+1));
    m.source=j.at("path").get<string>();
    if(m.source!="builtin:ground"&&m.source!="builtin:avenue"&&m.source!="builtin:building"&&m.source!="builtin:gallery"&&m.source!="builtin:polished"&&m.source!="builtin:spheres"&&m.source!="builtin:pedestal"&&
       m.source!="builtin:orbit"&&m.source!="builtin:knot") {
        m.source=assetKey(m.source);
        string ext=utf8(pathFromUTF8(m.source).extension());
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
        require(ext==".gltf"||ext==".glb","Model must be .gltf or .glb: "+m.source);
    }
    m.position=triple(j,"position",m.position);
    m.rotation=triple(j,"rotation",m.rotation);
    m.spin=triple(j,"spin",m.spin,-3600,3600);
    if(j.contains("motion")) {
        auto& anim=j.at("motion");
        fields(anim,{"travel","period","phase"});
        require(anim.contains("travel"),"motion needs travel");
        m.travel=triple(anim,"travel",vec3(0));
        m.period=number(anim,"period",6,.1f,3600);
        m.phase=number(anim,"phase",0,0,1);
    }
    if(j.contains("scale")&&j.at("scale").is_number())
        m.scale=vec3(number(j,"scale",1,-1000,1000));
    else m.scale=triple(j,"scale",m.scale,-1000,1000);
    require(glm::all(glm::greaterThanEqual(glm::abs(m.scale),vec3(.0001f))),m.name+" has zero or tiny scale");
    m.visible=j.value("visible",true);
    m.castsShadow=j.value("castsShadow",true);
    m.tint=triple(j,"tint",m.tint,0,10);
    return m;
}
PointLamp readPoint(const json& j,int index) {
    fields(j,{"name","position","color","radius","intensity","castsShadow","marker","flicker"});
    PointLamp light;
    light.name=title(j,"name","Point "+std::to_string(index+1));
    light.position=triple(j,"position",light.position);
    light.color=triple(j,"color",light.color,0,1);
    light.intensity=number(j,"intensity",1,0,10000);
    light.radius=number(j,"radius",3,.05f,1000);
    light.flicker=j.value("flicker",false);
    light.castsShadow=j.value("castsShadow",false);
    string m=j.value("marker","dot");
    require(m=="hidden"||m=="dot"||m=="flame","Unknown light marker "+m);
    light.marker=m=="hidden"?Marker::Hidden:m=="flame"?Marker::Flame:Marker::Dot;
    return light;
}
// Keep existing 1.0 scene lists usable without binding the renderer to their order.
json upgradeLegacy(const json& old) {
    string model=old.at("model").get<string>();
    string id=old.at("name").get<string>();
    string file;
    if(model=="Sponza")file=id=="Afterglow"?"night.json":"day.json";
    else if(model=="FlightHelmet")file="helmet.json";
    else if(model=="Spheres")file="alloy.json";
    json result=file.empty()?json::object():readObject(root/"scenes"/file);
    if(file.empty())result["models"]=json::array({json{{"path",model+"/"+model+".gltf"}}});
    result.update(old);
    result.erase("model");
    return result;
}
Preset parseScene(const json& j) {
    fields(j,{"name","label","models","pointLights","environment","eye","look","fov","near","far","firstSlice",
              "speed","panorama","sky","sun","sunColor","indirect","ambient","exposure","bloom","fog",
              "shadowCenter","shadowExtent","shadowDistance","shadowBudget","aoRadius","markers","lights",
              "generator","duration","tour","reflectionProbes"});
    Preset p;
    p.name=title(j,"name","Scene");
    require(p.name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==string::npos,
            "Scene name must be an ASCII project ID (use label for display text)");
    p.label=title(j,"label",p.name);
    readCamera(j,p.camera);
    p.moveSpeed=number(j,"speed",p.moveSpeed,.01f,100);
    p.panorama=j.value("panorama",false);
    p.markers=j.value("markers",false);
    p.environment=assetKey(j.value("environment","studio_small_08_1k.hdr"));
    p.sun=triple(j,"sun",p.sun);
    require(glm::length(p.sun)>.0001f,"Sun direction must be nonzero");
    // Preserve a unit vector across export/reload. Normalizing the same
    // floats a second time can shift a shadow edge on the depth grid.
    if(std::abs(glm::dot(p.sun,p.sun)-1.f)>1.e-6f)p.sun=glm::normalize(p.sun);
    p.sunColor=triple(j,"sunColor",p.sunColor,0,1000);
    p.indirect=triple(j,"indirect",p.indirect,0,100);
    p.ambient=number(j,"ambient",p.ambient,0,20);
    p.exposure=number(j,"exposure",p.exposure,-15,15);
    p.bloom=number(j,"bloom",p.bloom,0,5);
    p.fog=number(j,"fog",p.fog,0,1);
    p.aoRadius=number(j,"aoRadius",p.aoRadius,.01f,5);
    p.shadowCenter=triple(j,"shadowCenter",p.shadowCenter);
    if(j.contains("reflectionProbes")){
        const auto& probes=j.at("reflectionProbes");
        require(probes.is_array()&&probes.size()<=2,"Use at most two local probes");
        for(const auto& box:probes){
            fields(box,{"position","center","halfSize"});
            require(box.contains("position")&&box.contains("halfSize"),"Probes require position and halfSize");
            ReflectionBox capture;
            capture.point=triple(box,"position",vec3(0));
            capture.center=triple(box,"center",capture.point);
            capture.halfSize=triple(box,"halfSize",vec3(1),.05f,1000.f);
            require(glm::all(glm::lessThan(glm::abs(capture.point-capture.center),capture.halfSize)),
                    "Probe position must lie inside the box");
            p.probes.push_back(capture);
        }
    }
    p.shadowExtent=number(j,"shadowExtent",p.shadowExtent,.05f,1000);
    p.shadowDistance=number(j,"shadowDistance",p.shadowDistance,.2f,5000);
    p.shadowBudget=integer(j,"shadowBudget",2,0,maxLocalShadows);
    if(j.contains("sky")) {
        const auto& sky=j.at("sky");
        fields(sky,{"type","zenith","horizon","sunDisc","mix"});
        string type=sky.value("type","environment");
        require(type=="environment"||type=="gradient"||type=="studio","Unknown sky type "+type);
        p.sky.style=type=="gradient"?SkyMode::Gradient:type=="studio"?SkyMode::Studio:SkyMode::Environment;
        p.sky.mix=number(sky,"mix",p.sky.mix,0,10);
        p.sky.horizon=triple(sky,"horizon",p.sky.horizon,0);
        p.sky.zenith=triple(sky,"zenith",p.sky.zenith,0);
        p.sky.sunDisc=triple(sky,"sunDisc",p.sky.sunDisc,0);
    }
    require(j.contains("models")&&j.at("models").is_array()&&!j.at("models").empty(),"Expected a nonempty models array");
    for(auto& v:j.at("models")) {
        try {p.models.push_back(readInstance(v,int(p.models.size())));}
        catch(const std::exception& e) {throw std::runtime_error("models["+std::to_string(p.models.size())+"] "+e.what());}
    }
    if(j.contains("pointLights")) {
        const auto& arr=j.at("pointLights");
        require(arr.is_array()&&arr.size()<=maxLights,"Invalid pointLights array");
        for(auto& v:arr) {
            try {p.pointLights.push_back(readPoint(v,int(p.pointLights.size())));}
            catch(const std::exception& e) {throw std::runtime_error("pointLights["+std::to_string(p.pointLights.size())+"] "+e.what());}
        }
    }
    if(j.contains("generator")) {
        const auto& g=j.at("generator");
        fields(g,{"type","offset","power","seed"});
        string type=g.value("type","none");
        require(type=="orbit"||type=="swarm"||type=="none","Unknown generator "+type);
        p.generator.style=type=="swarm"?Fill::Swarm:type=="orbit"?Fill::Orbit:Fill::None;
        p.generator.power=number(g,"power",1,0,1000);
        p.generator.seed=Uint(integer(g,"seed",0,0,2147483647));
        p.generator.offset=triple(g,"offset",vec3(0));
    }
    p.lights=integer(j,"lights",int(p.pointLights.size()),0,p.lightLimit());
    p.duration=number(j,"duration",5,.2f,300);
    if(j.contains("tour")) {
        const auto& arr=j.at("tour");
        require(arr.is_array(),"tour must be a list of camera keys");
        for(const auto& v:arr) {
            fields(v,{"at","eye","look","fov"});
            float at=number(v,"at",-1,0,p.duration);
            require(at>=0&&(p.keys.empty()||at>p.keys.back().at),"Expected increasing tour key times");
            Camera c=p.camera;readCamera(v,c);
            p.keys.push_back({at,c});
        }
    }
    return p;
}
json xyz(vec3 v){return json::array({v.x,v.y,v.z});}
} // namespace

Gallery loadGallery(const fs::path& path) {
    Gallery gallery;
    auto document=readObject(path);
    json list;
    string start;
    if(document.is_object()&&document.contains("scenes")) {
        fields(document,{"version","startup","scenes"});
        integer(document,"version",2,2,2);
        list=document.at("scenes");
        start=document.value("startup","");
    } else if(document.is_object())list=json::array({document});
    else list=document;
    require(list.is_array()&&!list.empty(),"No scenes in "+utf8(path));
    std::set<string> ids;
    for(const auto& item:list) {
        fs::path source=path;
        try {
            json def=item;
            if(item.is_string()) {
                auto rel=pathFromUTF8(item.get<string>());
                require(!rel.has_root_path()&&rel.extension()==".json","Use a relative .json scene filename");
                source=path.parent_path()/rel;
                def=readObject(source);
            }
            Preset p=parseScene(def.contains("model")?upgradeLegacy(def):def);
            string key=p.name;
            std::transform(key.begin(),key.end(),key.begin(),[](unsigned char c){return char(std::tolower(c));});
            require(ids.insert(key).second,"Duplicate scene name "+p.name);
            if(p.name==start)gallery.start=int(gallery.scenes.size());
            gallery.scenes.push_back(std::move(p));
        } catch(const std::exception& e) {
            throw std::runtime_error(utf8(source.filename())+", scene "+std::to_string(gallery.scenes.size()+1)+": "+e.what());
        }
    }
    require(start.empty()||gallery.scenes.at(gallery.start).name==start,"Unknown startup scene "+start);
    return gallery;
}

// Export a new, standalone scene. Global light gains and the current sun rotation
// are folded into the authored values. Debug flags remain viewer preferences.
void exportPreset(const Settings& s,const fs::path& path) {
    require(!fs::exists(path),"The export file already exists");
    json j;
    j["name"]=s.name;j["label"]=s.label;
    j["eye"]=xyz(s.camera.eye);j["look"]=xyz(s.camera.look);j["fov"]=s.camera.fov;
    j["near"]=s.camera.nearClip;j["far"]=s.camera.farClip;
    j["firstSlice"]=s.camera.firstSlice;
    j["speed"]=s.moveSpeed;j["panorama"]=s.panorama;
    j["environment"]=s.environment;
    j["sky"]={{"type",s.sky.style==SkyMode::Studio?"studio":s.sky.style==SkyMode::Gradient?"gradient":"environment"},
        {"horizon",xyz(s.sky.horizon)},{"zenith",xyz(s.sky.zenith)},{"sunDisc",xyz(s.sky.sunDisc)},{"mix",s.sky.mix}};
    float angle=s.sunTurn+(s.cycleSun?32.f*std::sin(s.time*.38f):0.f);
    j["sun"]=xyz(vec3(glm::rotate(mat4(1),glm::radians(angle),vec3(0,1,0))*vec4(s.sun,0)));
    j["sunColor"]=xyz(s.sunColor*s.sunGain);j["indirect"]=xyz(s.indirect);
    j["ambient"]=s.ambient;j["exposure"]=s.exposure;j["bloom"]=s.bloom;
    j["fog"]=s.fog;j["aoRadius"]=s.aoRadius;
    j["shadowCenter"]=xyz(s.shadowCenter);j["shadowExtent"]=s.shadowExtent;
    j["shadowDistance"]=s.shadowDistance;j["shadowBudget"]=s.shadowBudget;
    j["markers"]=s.markers;j["lights"]=s.lights;
    for(const auto& box:s.probes)j["reflectionProbes"].push_back({
        {"position",xyz(box.point)},{"center",xyz(box.center)},{"halfSize",xyz(box.halfSize)}});
    j["models"]=json::array();
    for(auto& m:s.models) {
        j["models"].push_back({{"name",m.name},{"path",m.source},{"position",xyz(m.position)},
            {"rotation",xyz(m.rotation)},{"scale",xyz(m.scale)},{"tint",xyz(m.tint)},{"spin",xyz(m.spin)},
            {"visible",m.visible},{"castsShadow",m.castsShadow}});
        if(m.period>0)j["models"].back()["motion"]={
            {"travel",xyz(m.travel)},{"period",m.period},{"phase",m.phase}};
    }
    j["pointLights"]=json::array();
    for(auto& l:s.pointLights) {
        j["pointLights"].push_back({{"name",l.name},{"position",xyz(l.position)},{"color",xyz(l.color)},
           {"intensity",l.intensity*s.lightGain},{"radius",l.radius},{"flicker",l.flicker},
           {"castsShadow",l.castsShadow},{"marker",l.marker==Marker::Dot?"dot":l.marker==Marker::Flame?"flame":"hidden"}});
    }
    const auto& gen=s.generator;
    j["generator"]={{"type",gen.style==Fill::Swarm?"swarm":gen.style==Fill::Orbit?"orbit":"none"},
                    {"offset",xyz(gen.offset)},{"power",gen.power*s.lightGain},{"seed",gen.seed}};
    j["duration"]=s.duration;
    if(!s.keys.empty()) {
        j["tour"]=json::array();
        for(auto& k:s.keys)
            j["tour"].push_back({{"at",k.at},{"eye",xyz(k.camera.eye)},{"look",xyz(k.camera.look)},{"fov",k.camera.fov}});
    }
    // Check the exact serialized representation before creating a file.
    auto text=j.dump(2);
    (void)parseScene(json::parse(text));
    if(path.has_parent_path())fs::create_directories(path.parent_path());
    std::ofstream stream(path,std::ios::binary);
    stream<<text<<'\n';
    stream.close();
    require(stream.good(),"Scene export failed");
}
} // namespace atria
