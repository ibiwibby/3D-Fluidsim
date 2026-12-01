// Compare the new production driver against the independent existing host harness.
#define main cpu_driver_main
#include "../main.cpp"
#undef main
#define main old_host_checks_main
#include "../../src_surface/tests/host_checks.cpp"
#undef main
int main(){try{
    Config c;c.nx=c.ny=c.nz=12;c.gravity=-1e-4;
    Simulation actual(c);Host expected(c);
    for(int step=0;step<=300;++step){
        if(step){actual.step();expected.step();}
        for(int x=0;x<c.cells();++x){
            require(actual.g.type[x]==expected.g.type[x],"classification differs from host stages");
            require(actual.g.mass[x]==expected.g.mass[x],"mass differs from host stages");
            for(int i=0;i<Q;++i)require(actual.g.f[actual.g.at(i,x)]==expected.g.f[expected.g.at(i,x)],"population differs from host stages");
        }
    }
    std::cout<<"PASS: CPU driver exactly matches existing host stages for 300 steps\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
