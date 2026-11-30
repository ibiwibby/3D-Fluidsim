#include "lbm.hpp"
#include "tests.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

using namespace lbm;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
struct Options {
    int n=64, steps=100, warmup=10, repeats=5, threads=1, interval=10;
    double tau=.8;
    std::string out="results/demo", initial="vortex", dump;
};
int integer(const std::string& s) {
    std::size_t used=0; int v=std::stoi(s,&used);
    if(used!=s.size()) throw std::invalid_argument("Invalid integer: "+s);
    return v;
}
Options parse(int argc,char** argv) {
    Options o;
    for(int i=2;i<argc;++i) {
        std::string key=argv[i];
        if(i+1==argc) throw std::invalid_argument("Missing value for "+key);
        std::string v=argv[++i];
        if(key=="--n") o.n=integer(v);
        else if(key=="--steps") o.steps=integer(v);
        else if(key=="--warmup") o.warmup=integer(v);
        else if(key=="--repeats") o.repeats=integer(v);
        else if(key=="--threads") o.threads=integer(v);
        else if(key=="--interval") o.interval=integer(v);
        else if(key=="--tau") {std::size_t u=0;o.tau=std::stod(v,&u);if(u!=v.size()) throw std::invalid_argument("Invalid tau");}
        else if(key=="--out") o.out=v;
        else if(key=="--initial") o.initial=v;
        else if(key=="--dump") o.dump=v;
        else throw std::invalid_argument("Unknown option: "+key);
    }
    if(o.n<1 || o.steps<1 || o.warmup<0 || o.repeats<1 || o.threads<1 || o.interval<1)
        throw std::invalid_argument("n, steps, repeats, threads, interval must be positive; warmup >= 0");
    return o;
}
std::ofstream output(const fs::path& path) {
    if(!path.parent_path().empty()) fs::create_directories(path.parent_path());
    std::ofstream out;
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.open(path); out<<std::setprecision(17); return out;
}
void dump(const Solver& s,const std::string& path) {
    if(path.empty()) return;
    auto out=output(path);
    out<<"q,x,y,z,f\n";
    for(int q=0;q<Q;++q) for(int z=0;z<s.nz;++z) for(int y=0;y<s.ny;++y) for(int x=0;x<s.nx;++x)
        out<<q<<','<<x<<','<<y<<','<<z<<','<<s.f[q*s.cells+s.index(x,y,z)]<<'\n';
    out.close();
}
void vtk(const Solver& s,const fs::path& path) {
    auto out=output(path);
    out<<"# vtk DataFile Version 3.0\nD3Q27 CPU, lattice units\nASCII\nDATASET STRUCTURED_POINTS\nDIMENSIONS "
       <<s.nx<<' '<<s.ny<<' '<<s.nz<<"\nORIGIN 0 0 0\nSPACING 1 1 1\nPOINT_DATA "<<s.cells
       <<"\nSCALARS density double 1\nLOOKUP_TABLE default\n";
    for(std::size_t c=0;c<s.cells;++c) out<<s.macro(c).rho<<'\n';
    out<<"VECTORS velocity double\n";
    for(std::size_t c=0;c<s.cells;++c) {auto m=s.macro(c);out<<m.ux<<' '<<m.uy<<' '<<m.uz<<'\n';}
    out.close();
}
void demo(const Options& o) {
    Solver s(o.n,o.n,o.n,o.tau,o.threads); s.initialize(o.initial);
    auto initial=s.diagnostics();
    auto stats=output(fs::path(o.out)/"diagnostics.csv");
    auto slices=output(fs::path(o.out)/"slices.csv");
    stats<<"step,mass,relative_mass_error,px,py,pz,mean_kinetic_energy,rho_min,rho_max,max_speed,min_population\n";
    slices<<"step,plane,a,b,rho,ux,uy,uz\n";
    double compute=0;
    for(int t=0;t<=o.steps;++t) {
        if(t) {auto start=Clock::now();s.step();compute+=std::chrono::duration<double>(Clock::now()-start).count();}
        if(t%o.interval && t!=o.steps) continue;
        auto d=s.diagnostics();check_conservation(initial,d,s.cells);
        stats<<t<<','<<d.mass<<','<<(d.mass-initial.mass)/initial.mass<<','<<d.px<<','<<d.py<<','<<d.pz<<','
             <<d.energy<<','<<d.rho_min<<','<<d.rho_max<<','<<d.max_speed<<','<<d.min_population<<'\n';
        std::ostringstream name;name<<"flow_"<<std::setw(6)<<std::setfill('0')<<t<<".vtk";
        vtk(s,fs::path(o.out)/name.str());
        for(int plane=0;plane<3;++plane) for(int b=0;b<o.n;++b) for(int a=0;a<o.n;++a) {
            auto c=plane==0?s.index(a,b,o.n/2):(plane==1?s.index(a,o.n/2,b):s.index(o.n/2,a,b));
            auto m=s.macro(c);
            slices<<t<<','<<plane<<','<<a<<','<<b<<','<<m.rho<<','<<m.ux<<','<<m.uy<<','<<m.uz<<'\n';
        }
        std::cout<<"step="<<t<<" mass_error="<<double((d.mass-initial.mass)/initial.mass)<<" energy="<<double(d.energy)<<" max_speed="<<d.max_speed<<'\n';
    }
    stats.close();slices.close();dump(s,o.dump);
    std::cout<<"Demo compute seconds (excludes diagnostics/exports): "<<compute<<'\n';
}
void benchmark(const Options& o) {
    Solver s(o.n,o.n,o.n,o.tau,o.threads);
    int actual=1;
#ifdef _OPENMP
#pragma omp parallel num_threads(o.threads)
    {
#pragma omp single
        actual=omp_get_num_threads();
    }
#endif
    if(actual!=o.threads) throw std::runtime_error("Runtime did not provide requested thread count");
    std::cout<<"n,steps,warmup,repeat,threads,tau,seconds,ms_per_step,mlups,population_mib,mass_error,energy,initial\n";
    for(int r=0;r<o.repeats;++r) {
        s.initialize(o.initial);auto initial=s.diagnostics();
        for(int t=0;t<o.warmup;++t) s.step();
        // Reset after warming code/pages/team so every sample measures steps 0..steps.
        s.initialize(o.initial);
        auto start=Clock::now();
        for(int t=0;t<o.steps;++t) s.step();
        double seconds=std::chrono::duration<double>(Clock::now()-start).count();
        auto d=s.diagnostics();check_conservation(initial,d,s.cells);
        if(d.min_population<=0 || d.max_speed>.2) throw std::runtime_error("Benchmark left validated low-Mach regime");
        std::cout<<o.n<<','<<o.steps<<','<<o.warmup<<','<<r<<','<<actual<<','<<o.tau<<','<<seconds<<','
                 <<1000*seconds/o.steps<<','<<double(s.cells)*o.steps/seconds/1e6<<','<<2.*Q*s.cells*sizeof(double)/(1024*1024)
                 <<','<<double((d.mass-initial.mass)/initial.mass)<<','<<double(d.energy)<<','<<o.initial<<'\n';
    }
    dump(s,o.dump);
}
int main(int argc,char** argv) {
    try {
        std::cout<<std::setprecision(12);
#ifdef _OPENMP
        omp_set_dynamic(0);
#endif
        if(argc<2 || std::string(argv[1])=="--help") {
            std::cout<<"CPU-only D3Q27 BGK, float64, periodic boundaries\n"
                     <<"lbm test\nlbm bench|demo [--n 64 --steps 100 --threads 1 --tau .8]\n"
                     <<"  --initial vortex|pulse|shear|rest|uniform\n"
                     <<"  bench: --warmup 10 --repeats 5 [--dump populations.csv]\n"
                     <<"  demo: --interval 10 --out results/demo [--dump populations.csv]\n";
            return 0;
        }
        std::string mode=argv[1];
        if(mode=="test") {if(argc!=2) throw std::invalid_argument("test takes no options");tests();}
        else if(mode=="bench") benchmark(parse(argc,argv));
        else if(mode=="demo") demo(parse(argc,argv));
        else throw std::invalid_argument("Unknown command: "+mode);
    } catch(const std::exception& e) {std::cerr<<"ERROR: "<<e.what()<<'\n';return 1;}
}
