#pragma once
#include "experiment.hpp"
namespace atria {
struct Distribution {
    Delta delta;
    std::array<size_t,256> histogram{};
    size_t pixels=0,over4=0;
    double rmse=0;
    int rank(double q) const {
        size_t target=size_t(std::ceil(q*pixels)),count=0;
        for(int i=0;i<256;i++)if((count+=histogram[i])>=target)return i;
        throw std::runtime_error("Missing error samples");
    }
    Distribution(const Picture& ref,const Picture& test,vector<uint8_t>* map) {
        delta=compare(ref,test);
        pixels=ref.rgb.size()/4;
        if(map)map->resize(ref.rgb.size());
        for(size_t i=0;i<ref.rgb.size();i+=4) {
            int d=0;
            for(int c=0;c<3;c++) {
                size_t k=i+c;
                d=std::max(d,std::abs(int(ref.rgb[k])-int(test.rgb[k])));
                double e=double(ref.hdr[k])-test.hdr[k];rmse+=e*e;
            }
            ++histogram[d];over4+=d>4;
            if(map){
                // Discrete error legend: identical, 1, 2-4, 5-15, 16+ RGB levels.
                constexpr uint8_t color[5][4]={{9,15,25,255},{21,76,101,255},{31,196,183,255},
                                               {255,174,62,255},{249,68,106,255}};
                int band=int(d>0)+int(d>1)+int(d>4)+int(d>15);
                std::copy_n(color[band],4,map->data()+i);
            }
        }
        rmse=std::sqrt(rmse/(pixels*3.));
    }
};
} // namespace atria
