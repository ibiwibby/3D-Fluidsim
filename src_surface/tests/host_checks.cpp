#include "model.hpp"
#include "output.hpp"
#include <iostream>
#include <vector>
#include <algorithm>
using namespace surface;
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
struct Host {
    Config c;Grid g{};std::vector<std::vector<Real>> reals;std::vector<std::vector<int>> ints;
    Host(Config cfg):c(cfg){c.validate();g.n=c.cells();reals.resize(11);ints.resize(4);
        for(int a=0;a<11;++a)reals[a].resize(a<3?std::size_t(Q)*g.n:g.n);
        for(auto& a:ints)a.resize(g.n);
        g.f=reals[0].data();g.post=reals[1].data();g.next=reals[2].data();g.mass=reals[3].data();g.mass_next=reals[4].data();g.rho=reals[5].data();g.ux=reals[6].data();g.uy=reals[7].data();g.uz=reals[8].data();g.excess=reals[9].data();
        g.type=ints[0].data();g.proposal=ints[1].data();g.planned=ints[2].data();g.recipients=ints[3].data();
        for(int x=0;x<g.n;++x)initialize(x,g,c);
    }
    template<class F> void pass(F f){for(int x=0;x<g.n;++x)f(x,g,c);}
    void step(){pass(collide);pass(transport);pass(propose);pass(topology);pass(refill);pass(excess);pass(finalize);std::swap(g.f,g.next);}
    Real mass(){Real sum=0;for(int x=0;x<g.n;++x)sum+=g.mass[x];return sum;}
    void validate(bool rest=false){for(int x=0;x<g.n;++x){
        require(std::isfinite(g.mass[x]),"nonfinite mass");if(!wet(g.type[x]))continue;
        moments(x,g,c,g.f);require(g.rho[x]>0&&std::isfinite(g.rho[x]),"invalid rho");
        Real speed2=g.ux[x]*g.ux[x]+g.uy[x]*g.uy[x]+g.uz[x]*g.uz[x];
        require(std::isfinite(speed2)&&3*speed2<.01,"Mach limit");if(rest)require(speed2<1e-22,"rest motion");
        for(int i=0;i<Q;++i)require(std::isfinite(g.f[g.at(i,x)])&&g.f[g.at(i,x)]>=-1e-12,"invalid PDF");
        if(g.type[x]==Liquid)for(int i=1;i<Q;++i){int b=neighbor(x,i,c);require(b<0||g.type[b]!=Gas,"liquid touches gas");}
        if(g.type[x]==Interface)require(g.mass[x]/g.rho[x]>=-.25&&g.mass[x]/g.rho[x]<=1.25,"fill overshoot");
    }}
};
int main(){try{
    Real sum=0,force_mass=0,force_z=0;
    for(int i=0;i<Q;++i){sum+=w(i);require(cx(opp(i))==-cx(i)&&cy(opp(i))==-cy(i)&&cz(opp(i))==-cz(i),"opposites");
        Real s=source(i,.01,.02,-.01,-1e-5,1);force_mass+=s;force_z+=s*cz(i);}
    require(std::abs(sum-1)<1e-15&&std::abs(force_mass)<1e-18&&std::abs(force_z+5e-6)<1e-18,"quadrature/forcing moments");
    Config c;c.nx=c.ny=c.nz=12;c.dam=false;c.gravity=0;Host rest(c);Real initial=rest.mass();
    for(int s=0;s<100;++s){rest.step();rest.validate(true);require(std::abs(rest.mass()-initial)/initial<1e-12,"static mass");}
    std::cout<<"PASS: flat interface at rest, 100 steps\n";
    {
        // A small fringe outside the dam has interface neighbors but no bulk
        // liquid neighbors. Its mass must return to the surface, not disappear.
        Config cfg;cfg.nx=cfg.ny=cfg.nz=12;cfg.gravity=0;
        Host fringe(cfg);int site=5+12*(6+12*3);
        fringe.g.type[site]=Interface;fringe.g.mass[site]=.05;
        Real before=fringe.mass();fringe.step();fringe.validate();
        require(fringe.g.type[site]==Gas,"connected fringe not cleaned");
        require(std::abs(fringe.mass()-before)<1e-10,"fringe cleanup lost mass");
        Host isolated_fringe(cfg);site=9+12*(6+12*3);
        isolated_fringe.g.type[site]=Interface;isolated_fringe.g.mass[site]=.05;
        before=isolated_fringe.mass();isolated_fringe.step();isolated_fringe.validate();
        require(isolated_fringe.g.type[site]==Interface,"isolated water deleted");
        require(std::abs(isolated_fringe.mass()-before)<1e-10,"isolated mass lost");
        Host crowded(cfg);int receiver=6+12*(6+12*3),left=receiver-1,right=receiver+1;
        for(int x=0;x<crowded.g.n;++x){
            crowded.g.type[x]=crowded.g.planned[x]=Gas;
            crowded.g.mass[x]=crowded.g.mass_next[x]=0;crowded.g.rho[x]=1;
        }
        crowded.g.type[receiver]=crowded.g.planned[receiver]=Interface;
        crowded.g.mass[receiver]=crowded.g.mass_next[receiver]=1;
        for(int x:{left,right}){crowded.g.type[x]=Interface;crowded.g.mass[x]=crowded.g.mass_next[x]=.2;}
        before=crowded.mass();crowded.pass(excess);crowded.pass(finalize);
        require(crowded.g.type[left]==Interface&&crowded.g.type[right]==Interface,"unsafe cleanup not deferred");
        require(crowded.g.mass[receiver]==1&&std::abs(crowded.mass()-before)<1e-12,"shared recipient overfilled");
        std::cout<<"PASS: conservative fringe cleanup and isolated-cell retention\n";
    }
    c.dam=true;c.gravity=-1e-4;Host dam(c);initial=dam.mass();std::vector<int> original(dam.g.type,dam.g.type+dam.g.n);int changes=0;
    for(int s=0;s<1000;++s){dam.step();dam.validate();require(std::abs(dam.mass()-initial)/initial<1e-10,"dam mass");}
    for(int x=0;x<dam.g.n;++x)changes+=dam.g.type[x]!=original[x];require(changes>0,"no interface motion");
    std::cout<<"PASS: dam, 1000 steps, mass conserved; changed cells="<<changes<<"\n";
    Config defaults;Host full(defaults);initial=full.mass();
    std::vector<int> old_types(full.g.type,full.g.type+full.g.n);
    for(int step=0;step<defaults.steps;++step){full.step();full.validate();}
    require(std::abs(full.mass()-initial)/initial<1e-10,"default case mass");
    int moved=0;for(int x=0;x<full.g.n;++x)moved+=old_types[x]!=full.g.type[x];
    require(moved>0,"default case has no type transitions");
    std::cout<<"PASS: default 32 cubed dam, 1000 steps; changed cells="<<moved<<"\n";
    // Deliberately force both conversion directions and verify conservative redistribution.
    c.gravity=0;Host transitions(c);int liquid_events=0,gas_events=0;
    for(int x=0;x<transitions.g.n;++x)if(transitions.g.type[x]==Interface){
        transitions.g.mass[x]=(x%2?1.02:-.02);if(x%2)++liquid_events;else ++gas_events;
    }
    initial=transitions.mass();transitions.step();require(liquid_events&&gas_events,"missing transition setup");
    require(std::abs(transitions.mass()-initial)<1e-10,"conversion lost mass");
    std::cout<<"PASS: simultaneous fill/empty conservation\n";
    // No redistribution target: keep the interface and its exact excess mass.
    Host isolated(c);int center=6+c.nx*(6+c.ny*6);
    for(int x=0;x<isolated.g.n;++x){isolated.g.type[x]=Liquid;isolated.g.planned[x]=Liquid;
        isolated.g.mass_next[x]=1;isolated.g.rho[x]=1;}
    isolated.g.type[center]=Interface;isolated.g.mass_next[center]=1.2;
    isolated.pass(excess);isolated.pass(finalize);
    require(isolated.g.type[center]==Interface&&isolated.g.mass[center]==1.2,"recipient-free conversion discarded mass");
    // Reverse cell traversal within each pass to expose accidental in-place dependencies.
    Host forward(c),reverse(c);
    for(int x=0;x<forward.g.n;++x)if(forward.g.type[x]==Interface)
        forward.g.mass[x]=reverse.g.mass[x]=(x%2?1.02:-.02);
    auto reverse_pass=[&](auto fn){for(int x=reverse.g.n-1;x>=0;--x)fn(x,reverse.g,c);};
    for(int step=0;step<20;++step){
        forward.step();reverse_pass(collide);reverse_pass(transport);reverse_pass(propose);
        reverse_pass(topology);reverse_pass(refill);reverse_pass(excess);reverse_pass(finalize);
        std::swap(reverse.g.f,reverse.g.next);
    }
    for(int x=0;x<forward.g.n;++x){require(forward.g.type[x]==reverse.g.type[x]&&forward.g.mass[x]==reverse.g.mass[x],"traversal-dependent interface");
        for(int i=0;i<Q;++i)require(forward.g.f[forward.g.at(i,x)]==reverse.g.f[reverse.g.at(i,x)],"traversal-dependent populations");}
    std::cout<<"PASS: deferred conversion and traversal-order independence\n";
    Config collision;collision.nx=64;collision.opposing_dams=true;
    const int row=collision.nx*(collision.ny/2+collision.ny);
    for(int x=0;x<collision.nx;++x)
        require(occupied(row+x,collision)==occupied(row+collision.nx-1-x,collision),"Opposing reservoirs are asymmetric");
    require(occupied(row+1,collision)&&!occupied(row+collision.nx/2,collision),"Opposing reservoirs are not separated");
    Config slide;slide.nx=112;slide.ny=48;slide.nz=64;slide.waterfall=slide.slide=true;
    slide.ledge_length=72;slide.ledge_drop=12;slide.validate();
    const int drain=slide.drain_x()+slide.nx*(slide.ny/2+slide.ny*slide.ledge_top(slide.drain_x()));
    require(!solid_type(drain,slide)&&solid_type(drain+slide.drain_radius()+1,slide)==2,"Slide deck or drain geometry is incorrect");
    require(!occupied(drain-slide.nx*slide.ny,slide),"Catch basin should start dry");
    Config spiral;spiral.nx=spiral.ny=80;spiral.nz=96;spiral.spiral=true;spiral.validate();
    auto flume=SpiralSite{25,.6,0};
    require(flume.floor(spiral,0)>flume.floor(spiral,1),"Spiral turns are not vertically separated");
    for(int turn=0;turn<2;++turn){
        flume.z=flume.floor(spiral,turn);
        require(spiral_solid(flume,spiral),"Spiral has a gap in its floor");
        ++flume.z;
        require(!spiral_solid(flume,spiral),"Spiral channel is blocked");
    }
    auto spill=SpiralSite{32,.855,0};
    spill.z=spill.floor(spiral,0)+2;
    require(!spiral_solid(spill,spiral),"Spiral spillway is blocked");
    Fields f;const int n=c.cells();f.density.resize(n,1);f.velocity.resize(3*n);f.fraction.resize(n,.5);f.mass.resize(n,.5);f.types.resize(n,Interface);f.solid.resize(n,0);
    for(int x=0;x<n;++x){f.velocity[3*x]=x;f.velocity[3*x+1]=2*x;f.velocity[3*x+2]=-x;}
    write_vti("build/host/sample.vti",c,f,7);write_pvd("build/host/sample.pvd",{{7,"sample.vti"}});
    std::cout<<"PASS: host algorithm tests (not CUDA execution)\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
