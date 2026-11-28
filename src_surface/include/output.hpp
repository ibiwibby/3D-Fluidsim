#pragma once
#include "model.hpp"
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <utility>
#include <cstdint>
#include <iomanip>
namespace surface {
struct Fields {
    std::vector<Real> density,velocity,fraction,mass,types,solid;
};
inline void write_vti(const std::filesystem::path& path,const Config& c,const Fields& f,int step){
    static_assert(sizeof(Real)==8,"Float64 required");
    std::uint16_t one=1;
    if(*reinterpret_cast<unsigned char*>(&one)!=1)throw std::runtime_error("Little endian required");
    const std::vector<Real>* arrays[]={&f.density,&f.velocity,&f.fraction,&f.mass,&f.types,&f.solid};
    const char* names[]={"density","velocity","liquid_fraction","liquid_mass","cell_type","solid"};
    std::ofstream o;o.exceptions(std::ios::badbit|std::ios::failbit);o.open(path,std::ios::binary);
    o<<"<?xml version=\"1.0\"?>\n<VTKFile type=\"ImageData\" version=\"1.0\" byte_order=\"LittleEndian\" header_type=\"UInt64\">\n";
    std::string extent="0 "+std::to_string(c.nx-1)+" 0 "+std::to_string(c.ny-1)+" 0 "+std::to_string(c.nz-1);
    o<<"<ImageData WholeExtent=\""<<extent<<"\" Origin=\"0 0 0\" Spacing=\"1 1 1\"><FieldData>"
     <<"<DataArray type=\"Float64\" Name=\"TimeValue\" NumberOfTuples=\"1\" format=\"ascii\">"<<step<<"</DataArray></FieldData>"
     <<"<Piece Extent=\""<<extent<<"\"><PointData Scalars=\"liquid_fraction\" Vectors=\"velocity\">\n";
    std::uint64_t offset=0;
    for(int a=0;a<6;++a){
        int components=a==1?3:1;
        if(arrays[a]->size()!=std::size_t(c.cells())*components)throw std::runtime_error("Incorrect output size");
        o<<"<DataArray type=\"Float64\" Name=\""<<names[a]<<"\" NumberOfComponents=\""<<components<<"\" format=\"appended\" offset=\""<<offset<<"\"/>\n";
        offset+=8+8*arrays[a]->size();
    }
    o<<"</PointData><CellData/></Piece></ImageData>\n<AppendedData encoding=\"raw\">_";
    for(auto a:arrays){std::uint64_t bytes=8*a->size();o.write(reinterpret_cast<const char*>(&bytes),8);o.write(reinterpret_cast<const char*>(a->data()),bytes);}
    o<<"\n</AppendedData></VTKFile>\n";o.close();
}
inline void write_pvd(const std::filesystem::path& path,const std::vector<std::pair<int,std::string>>& frames){
    std::ofstream o;o.exceptions(std::ios::badbit|std::ios::failbit);o.open(path);
    o<<"<?xml version=\"1.0\"?>\n<VTKFile type=\"Collection\" version=\"0.1\" byte_order=\"LittleEndian\"><Collection>\n";
    for(const auto& f:frames)o<<"<DataSet timestep=\""<<f.first<<"\" group=\"\" part=\"0\" file=\""<<f.second<<"\"/>\n";
    o<<"</Collection></VTKFile>\n";o.close();
}
}
