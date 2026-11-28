#include "model.hpp"
#include "output.hpp"
#include <cuda_runtime.h>
#include <iostream>
#include <sstream>
#include <algorithm>
#include <limits>
using namespace surface;
#define CUDA(call) do { auto status=(call);if(status!=cudaSuccess)throw std::runtime_error(std::string(#call)+": "+cudaGetErrorString(status)); } while(0)
#define KERNEL(name) __global__ void k_##name(Grid g,Config c){int x=blockIdx.x*blockDim.x+threadIdx.x;if(x<g.n)name(x,g,c);}
KERNEL(initialize) KERNEL(collide) KERNEL(transport) KERNEL(propose) KERNEL(topology) KERNEL(refill) KERNEL(excess) KERNEL(finalize)
__global__ void validate(Grid g,Config c,int* error){
    int x=blockIdx.x*blockDim.x+threadIdx.x;if(x>=g.n)return;
    if(!isfinite(g.mass[x]))atomicExch(error,1);
    if(!wet(g.type[x]))return;
    Real r=0,mx=0,my=0,mz=0;
    for(int i=0;i<Q;++i){Real f=g.f[g.at(i,x)];if(!isfinite(f)||f< -1e-12)atomicExch(error,2);r+=f;mx+=f*cx(i);my+=f*cy(i);mz+=f*cz(i);}
    if(!isfinite(r)||r<=0){atomicExch(error,3);return;}
    Real ux=mx/r,uy=my/r,uz=mz/r+.5*c.gravity;
    if(3*(ux*ux+uy*uy+uz*uz)>=.01)atomicExch(error,4);
    if(g.type[x]==Liquid)for(int i=1;i<Q;++i){int b=neighbor(x,i,c);if(b>=0&&g.type[b]==Gas)atomicExch(error,5);}
    // Large unhandled overfill/underfill signals interface failure; never silently clip mass.
    if(g.type[x]==Interface&&(g.mass[x]/r<-.25||g.mass[x]/r>1.25))atomicExch(error,6);
}
class Simulation {
    std::vector<void*> allocations;
    template<class T> T* alloc(std::size_t n){T* ptr=nullptr;CUDA(cudaMalloc(reinterpret_cast<void**>(&ptr),n*sizeof(T)));allocations.push_back(ptr);return ptr;}
public:
    Config c;Grid g{};int* error=nullptr;int completed_steps=0;
    explicit Simulation(Config cfg):c(cfg){
        c.validate();g.n=c.cells();
        try{
            g.f=alloc<Real>(std::size_t(Q)*g.n);g.post=alloc<Real>(std::size_t(Q)*g.n);g.next=alloc<Real>(std::size_t(Q)*g.n);
            g.mass=alloc<Real>(g.n);g.mass_next=alloc<Real>(g.n);g.rho=alloc<Real>(g.n);
            g.ux=alloc<Real>(g.n);g.uy=alloc<Real>(g.n);g.uz=alloc<Real>(g.n);g.excess=alloc<Real>(g.n);
            g.type=alloc<int>(g.n);g.proposal=alloc<int>(g.n);g.planned=alloc<int>(g.n);g.recipients=alloc<int>(g.n);error=alloc<int>(1);
            k_initialize<<<(g.n+127)/128,128>>>(g,c);CUDA(cudaGetLastError());CUDA(cudaDeviceSynchronize());
        }catch(...){for(void* p:allocations)cudaFree(p);throw;}
    }
    Simulation(const Simulation&)=delete;Simulation& operator=(const Simulation&)=delete;
    ~Simulation(){for(void* p:allocations)cudaFree(p);}
    void check(){
        CUDA(cudaMemset(error,0,sizeof(int)));validate<<<(g.n+127)/128,128>>>(g,c,error);CUDA(cudaGetLastError());
        int code=0;CUDA(cudaMemcpy(&code,error,sizeof(int),cudaMemcpyDeviceToHost));
        if(code){
            std::ostringstream message;
            message<<"GPU validation failed at step "<<completed_steps<<", code "<<code
                   <<" (1 mass, 2 population, 3 density, 4 Mach>=0.1, 5 topology, 6 fill overshoot)";
            if(code==4){
                auto f=fields();int peak=0;Real maximum=-1;
                for(int x=0;x<g.n;++x)if(wet(int(f.types[x]))){
                    Real a=f.velocity[3*x],b=f.velocity[3*x+1],d=f.velocity[3*x+2];
                    Real speed2=a*a+b*b+d*d;
                    if(speed2>maximum){maximum=speed2;peak=x;}
                }
                int counts[4]={};
                for(int i=1;i<Q;++i){int b=neighbor(peak,i,c);++counts[b<0?Solid:int(f.types[b])];}
                message<<"; fastest wet cell xyz=("<<peak%c.nx<<','<<(peak/c.nx)%c.ny<<','<<peak/(c.nx*c.ny)
                       <<") type="<<f.types[peak]<<" raw_fill="<<f.mass[peak]/f.density[peak]
                       <<" velocity=("<<f.velocity[3*peak]<<','<<f.velocity[3*peak+1]<<','<<f.velocity[3*peak+2]
                       <<") Mach="<<std::sqrt(3*maximum)<<" neighbors gas/liquid/interface/solid="
                       <<counts[Gas]<<'/'<<counts[Liquid]<<'/'<<counts[Interface]<<'/'<<counts[Solid];
            }
            throw std::runtime_error(message.str());
        }
    }
    void step(){
#define PASS(name) k_##name<<<(g.n+127)/128,128>>>(g,c);CUDA(cudaGetLastError())
        PASS(collide);PASS(transport);PASS(propose);PASS(topology);PASS(refill);PASS(excess);PASS(finalize);
#undef PASS
        std::swap(g.f,g.next);++completed_steps;check();
    }
    Fields fields(){
        std::vector<Real> pop(std::size_t(Q)*g.n),mass(g.n);std::vector<int> type(g.n);
        CUDA(cudaMemcpy(pop.data(),g.f,pop.size()*sizeof(Real),cudaMemcpyDeviceToHost));
        CUDA(cudaMemcpy(mass.data(),g.mass,g.n*sizeof(Real),cudaMemcpyDeviceToHost));
        CUDA(cudaMemcpy(type.data(),g.type,g.n*sizeof(int),cudaMemcpyDeviceToHost));
        Fields f;f.density.resize(g.n);f.velocity.resize(3*g.n);f.fraction.resize(g.n);f.mass=mass;f.types.resize(g.n);f.solid.resize(g.n);
        for(int x=0;x<g.n;++x){f.types[x]=type[x];f.solid[x]=type[x]==Solid?1:0;if(!wet(type[x]))continue;
            Real r=0,ux=0,uy=0,uz=0;
            for(int i=0;i<Q;++i){Real v=pop[g.at(i,x)];r+=v;ux+=v*cx(i);uy+=v*cy(i);uz+=v*cz(i);}
            f.density[x]=r;f.velocity[3*x]=ux/r;f.velocity[3*x+1]=uy/r;f.velocity[3*x+2]=uz/r+.5*c.gravity;
            f.fraction[x]=type[x]==Liquid?1:bounded(mass[x]/r);
        }
        return f;
    }
};
struct Stats {Real mass=0,speed=0,liquid_speed=0,interface_speed=0,min_fill=1,max_fill=0;int interfaces=0;};
Stats stats(const Fields& f){
    Stats s;
    for(std::size_t x=0;x<f.mass.size();++x){s.mass+=f.mass[x];
        Real a=f.velocity[3*x],b=f.velocity[3*x+1],c=f.velocity[3*x+2];s.speed=std::max(s.speed,std::sqrt(a*a+b*b+c*c));
        Real speed=std::sqrt(a*a+b*b+c*c);
        if(f.types[x]==Liquid)s.liquid_speed=std::max(s.liquid_speed,speed);
        if(f.types[x]==Interface)s.interface_speed=std::max(s.interface_speed,speed);
        if(f.types[x]==Interface){++s.interfaces;Real e=f.mass[x]/f.density[x];s.min_fill=std::min(s.min_fill,e);s.max_fill=std::max(s.max_fill,e);}
    }return s;
}
void run(Config c,const std::filesystem::path& path,bool check_only=false){
    Simulation sim(c);sim.check();Fields start=sim.fields();Real initial=stats(start).mass;
    std::vector<std::pair<int,std::string>> frames;std::ofstream diagnostics;
    if(!check_only){
        if(std::filesystem::exists(path)&&!std::filesystem::is_empty(path))throw std::runtime_error("Output directory must be empty: "+path.string());
        std::filesystem::create_directories(path);diagnostics.exceptions(std::ios::badbit|std::ios::failbit);diagnostics.open(path/"diagnostics.csv");
        diagnostics<<"step,liquid_mass,relative_mass_error,max_speed,max_mach,interface_cells,min_raw_fraction,max_raw_fraction,max_liquid_speed,max_interface_speed\n";
        std::ofstream meta;meta.exceptions(std::ios::badbit|std::ios::failbit);meta.open(path/"run.txt");meta<<"scene="<<(c.dam?"dam":"tank")<<"\nsize="<<c.nx<<","<<c.ny<<","<<c.nz<<"\nsteps="<<c.steps<<"\noutput_every="<<c.output_every<<"\ntau="<<c.tau<<"\ngravity_z="<<c.gravity<<"\natmospheric_density=1\nsurface_tension=0\n";
    }
    for(int step=0;step<=c.steps;++step){
        if(step)sim.step();
        if(step%c.output_every&&step!=c.steps)continue;
        Fields f=sim.fields();Stats s=stats(f);Real err=std::abs(s.mass-initial)/initial;
        if(!std::isfinite(s.mass)||err>1e-9)throw std::runtime_error("Liquid mass conservation failed at step "+std::to_string(step));
        if(check_only&&!c.dam&&c.gravity==0&&s.speed>1e-11)throw std::runtime_error("Static surface acquired velocity");
        std::cout<<"step="<<step<<" mass="<<std::setprecision(15)<<s.mass<<" relative_error="<<err<<" max_speed="<<s.speed<<" interfaces="<<s.interfaces<<'\n';
        if(!check_only){
            std::ostringstream name;name<<"surface_"<<std::setw(6)<<std::setfill('0')<<step<<".vti";
            write_vti(path/name.str(),c,f,step);frames.emplace_back(step,name.str());write_pvd(path/"flow.pvd",frames);
            diagnostics<<std::setprecision(17)<<step<<','<<s.mass<<','<<err<<','<<s.speed<<','<<s.speed*std::sqrt(3.)<<','<<s.interfaces<<','<<s.min_fill<<','<<s.max_fill<<','<<s.liquid_speed<<','<<s.interface_speed<<'\n';diagnostics.flush();
        }
    }
    if(check_only&&c.dam){
        Fields end=sim.fields();int changed=0;
        for(std::size_t x=0;x<end.types.size();++x)changed+=end.types[x]!=start.types[x];
        if(!changed)throw std::runtime_error("No interface type changes in moving-surface check");
    }
}
int main(int argc,char** argv){try{
    Config c;std::string path="../../results/surface128";bool test=false,info=false,gravity_given=false;int scene_flags=0;
    for(int a=1;a<argc;++a){std::string arg=argv[a];auto value=[&](){if(++a>=argc)throw std::invalid_argument("Missing value for "+arg);return std::string(argv[a]);};
        auto integer=[&](){auto v=value();std::size_t pos;int n=std::stoi(v,&pos);if(pos!=v.size())throw std::invalid_argument("Invalid integer");return n;};
        auto real=[&](){auto v=value();std::size_t pos;Real n=std::stod(v,&pos);if(pos!=v.size())throw std::invalid_argument("Invalid real");return n;};
        if(arg=="--tank"){c.dam=false;++scene_flags;}else if(arg=="--dam"){c.dam=true;++scene_flags;}
        else if(arg=="--size")c.nx=c.ny=c.nz=integer();
        else if(arg=="--steps")c.steps=integer();else if(arg=="--output-every")c.output_every=integer();
        else if(arg=="--gravity"){c.gravity=real();gravity_given=true;}else if(arg=="--tau")c.tau=real();else if(arg=="--output")path=value();
        else if(arg=="--check")test=true;else if(arg=="--device-info")info=true;
        else if(arg=="--help"){std::cout<<"surface [--tank|--dam] [--size N] [--steps N] [--output-every N] [--gravity negative_gz] [--tau T] [--output DIR]\n--tank defaults to no gravity; --dam (default) uses -1.5625e-7. Default: 128 cubed, 16000 steps, save every 1600. --check runs GPU regressions. --device-info\n";return 0;}
        else throw std::invalid_argument("Unknown option: "+arg);
    }
    if(scene_flags>1)throw std::invalid_argument("Choose only one scene flag");
    if(!c.dam&&!gravity_given)c.gravity=0;
    c.validate();cudaDeviceProp device{};CUDA(cudaGetDeviceProperties(&device,0));std::cout<<"GPU: "<<device.name<<'\n';if(info)return 0;
    if(test){Config t;t.nx=t.ny=t.nz=12;t.dam=false;t.gravity=0;t.steps=100;t.output_every=10;run(t,"",true);
        t.dam=true;t.gravity=-1e-4;t.steps=1000;run(t,"",true);
        // Regression for the former low-fill remnant Mach failure near 2100.
        t.nx=t.ny=t.nz=32;t.tau=.8;t.gravity=-5e-5;t.steps=5000;t.output_every=500;
        run(t,"",true);std::cout<<"GPU surface checks: PASS\n";
    }else run(c,path);
    return 0;
}catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<'\n';return 1;}}
