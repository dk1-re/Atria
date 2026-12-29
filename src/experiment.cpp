#include "experiment.hpp"
namespace atria {
Picture capture(const Renderer& r) {
    Picture p;p.rgb=readPixels(r.targets.output);p.hdr.resize(p.rgb.size());
    glGetTextureImage(r.targets.hdr.color,0,GL_RGBA,GL_FLOAT,
                      GLsizei(p.hdr.size()*sizeof(float)),p.hdr.data());
    return p;
}
Delta compare(const Picture& a,const Picture& b) {
    Delta d;
    require(a.rgb.size()==b.rgb.size()&&!a.rgb.empty(),"Frame size mismatch");
    for(size_t i=0;i<a.rgb.size();i+=4) {
        int e=0;
        for(int j=0;j<3;++j) {
            auto k=i+j;
            require(std::isfinite(a.hdr[k])&&std::isfinite(b.hdr[k]),"HDR NaN or infinity");
            auto v=std::abs(int(a.rgb[k])-int(b.rgb[k]));
            d.mean+=v;e=std::max(e,v);d.hdr=std::max(d.hdr,std::abs(a.hdr[k]-b.hdr[k]));
        }
        d.changed+=e!=0;d.peak=std::max(d.peak,e);
    }
    d.mean/=double(a.rgb.size()/4)*3.;
    return d;
}
double quantile(const vector<Record>& data,int column,double q) {
    vector<double> values;values.reserve(data.size());
    for(auto& p:data)values.push_back(column<0?p.cpu:column>=Timings::stages?p.gpu.total():p.gpu.ms[column]);
    std::sort(values.begin(),values.end());
    return values.at(size_t(std::ceil(q*values.size()))-1);
}

} // namespace atria
