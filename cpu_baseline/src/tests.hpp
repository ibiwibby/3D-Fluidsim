#pragma once
#include "lbm.hpp"
#include <iostream>
#include <random>

namespace lbm {
inline void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error("TEST FAILED: " + message);
}
inline double difference(const std::vector<double>& a,const std::vector<double>& b) {
    double e=0;
    for (std::size_t i=0;i<a.size();++i) e=std::max(e,std::abs(a[i]-b[i]));
    return e;
}
// Deliberately slow independent AoS collision followed by modulo-based PULL.
// Shares only the velocity table, whose moments and ordering are tested below.
inline void reference_step(Solver& s) {
    std::vector<std::array<double,Q>> post(s.cells);
    for (std::size_t c=0;c<s.cells;++c) {
        double rho=0; std::array<double,3> u{};
        for (int q=0;q<Q;++q) {
            double v=s.f[q*s.cells+c]; rho+=v;
            u[0]+=v*directions[q].x; u[1]+=v*directions[q].y; u[2]+=v*directions[q].z;
        }
        for (auto& v:u) v/=rho;
        for (int q=0;q<Q;++q) {
            const auto& d=directions[q];
            double dot=d.x*u[0]+d.y*u[1]+d.z*u[2];
            double eq=rho*d.w*(1.+3.*dot+4.5*dot*dot-1.5*(u[0]*u[0]+u[1]*u[1]+u[2]*u[2]));
            post[c][q]=(1.-1./s.tau)*s.f[q*s.cells+c]+eq/s.tau;
        }
    }
    for (int z=0;z<s.nz;++z) for(int y=0;y<s.ny;++y) for(int x=0;x<s.nx;++x)
        for(int q=0;q<Q;++q) {
            const auto& d=directions[q];
            int X=(x-d.x+s.nx)%s.nx,Y=(y-d.y+s.ny)%s.ny,Z=(z-d.z+s.nz)%s.nz;
            s.next[q*s.cells+s.index(x,y,z)]=post[s.index(X,Y,Z)][q];
        }
    s.f.swap(s.next);
}
inline void tests() {
    // Tensor-product Gaussian quadrature through total degree 4.
    for(int a=0;a<=4;++a) for(int b=0;b<=4-a;++b) for(int c=0;c<=4-a-b;++c) {
        double sum=0;
        for(auto d:directions) sum+=d.w*std::pow(d.x,a)*std::pow(d.y,b)*std::pow(d.z,c);
        auto moment=[](int n){ return n%2 ? 0. : (n==0 ? 1. : 1./3); };
        require(std::abs(sum-moment(a)*moment(b)*moment(c))<2e-15,"quadrature moment");
    }
    std::cout<<"PASS lattice moments through degree 4\n";
    for (auto shape: {std::array<int,3>{3,4,5},std::array<int,3>{1,2,3}}) {
        Solver s(shape[0],shape[1],shape[2]);
        for(std::size_t i=0;i<s.f.size();++i) s.f[i]=double(i+1);
        auto before=s.f; s.step(false);
        for(int z=0;z<s.nz;++z) for(int y=0;y<s.ny;++y) for(int x=0;x<s.nx;++x)
            for(int q=0;q<Q;++q) {
                // Derive direction from the public ordering, not from the table.
                int dx=q%3-1,dy=(q/3)%3-1,dz=q/9-1;
                auto src=s.index((x-dx+s.nx)%s.nx,(y-dy+s.ny)%s.ny,(z-dz+s.nz)%s.nz);
                require(s.f[q*s.cells+s.index(x,y,z)]==before[q*s.cells+src],"stream routing");
            }
    }
    std::cout<<"PASS labeled streaming on asymmetric and degenerate grids\n";
    Solver collision(1,1,1,1); collision.initialize("rest");
    auto equilibrium_state=collision.f;
    collision.f[12]+=.01; collision.f[14]+=.01; collision.f[13]-=.02;
    collision.step();
    require(difference(collision.f,equilibrium_state)<1e-15,"tau=1 collision fixture");
    std::cout<<"PASS nonequilibrium collision fixture\n";
    for (const auto& kind: {"rest","uniform"}) {
        Solver s(7,6,5); s.initialize(kind); auto initial=s.f;
        for(int t=0;t<1000;++t) s.step();
        require(difference(s.f,initial)<2e-13,"uniform-state invariance");
    }
    std::cout<<"PASS rest and moving equilibrium for 1000 steps\n";
    for (double tau:{.6,.8,1.,1.3}) {
        Solver s(7,5,9,tau), r(7,5,9,tau);
        s.initialize("vortex");
        std::mt19937 rng(42); std::uniform_real_distribution<double> noise(-1e-5,1e-5);
        for(auto& v:s.f) v+=noise(rng);
        r.f=s.f; auto initial=s.diagnostics();
        for(int t=0;t<30;++t) { s.step(); reference_step(r); }
        require(difference(s.f,r.f)<3e-14,"independent reference populations");
        check_conservation(initial,s.diagnostics(),s.cells);
    }
    std::cout<<"PASS independent reference + mass/momentum, 4 relaxation times\n";
#ifdef _OPENMP
    Solver serial(13,11,9,.8,1), parallel(13,11,9,.8,4);
    serial.initialize("vortex"); parallel.f=serial.f;
    for(int t=0;t<100;++t) { serial.step(); parallel.step(); }
    require(serial.f==parallel.f,"thread-count bitwise agreement");
    std::cout<<"PASS 1 vs 4 threads: bitwise identical populations\n";
#endif
    // Continuum shear decay: ux=A sin(k y) exp(-nu k^2 t), nu=(tau-.5)/3.
    // Refine space by 2 and time by 4 for the same dimensionless decay time.
    double previous=1;
    for(int n:{16,32,64}) {
        Solver s(3,n,3,.8); s.initialize("shear",.001);
        int steps=n*n/4;
        for(int t=0;t<steps;++t) s.step();
        double amplitude=0;
        for(int y=0;y<n;++y) amplitude+=2*s.macro(s.index(0,y,0)).ux*std::sin(2*pi*y/n)/n;
        double expected=.001*std::exp(-(.8-.5)/3*std::pow(2*pi/n,2)*steps);
        double error=std::abs(amplitude/expected-1);
        std::cout<<"shear N="<<n<<" steps="<<steps<<" relative_error="<<error<<" refinement_ratio="<<previous/error<<'\n';
        require(error<.03 && (n==16 || previous/error>3.5),"second-order shear convergence");
        previous=error;
    }
    std::cout<<"PASS analytic viscosity and second-order convergence\n";
    for (const auto& kind:{"pulse","vortex"}) {
        Solver s(24,24,24); s.initialize(kind); auto initial=s.diagnostics();
        for(int t=0;t<300;++t) s.step();
        auto final=s.diagnostics(); check_conservation(initial,final,s.cells);
        require(final.min_population>0 && final.max_speed<.1,"stable low-Mach evolution");
        if(std::string(kind)=="vortex") require(final.energy<initial.energy,"vortex energy decays");
        std::cout<<"PASS "<<kind<<" 300 steps mass_error="<<double((final.mass-initial.mass)/initial.mass)<<'\n';
    }
    bool rejected=false;
    try { Solver bad(0,4,4); } catch(const std::invalid_argument&) {rejected=true;}
    require(rejected,"bad dimensions rejected"); rejected=false;
    try { Solver bad(4,4,4,.5); } catch(const std::invalid_argument&) {rejected=true;}
    require(rejected,"bad tau rejected");
    Solver bad(3,3,3); bad.initialize("rest"); bad.f[0]=std::numeric_limits<double>::quiet_NaN();
    rejected=false; try {bad.step();} catch(const std::runtime_error&) {rejected=true;}
    require(rejected,"NaN state rejected");
    std::cout<<"PASS invalid-input and nonfinite-state rejection\nALL TESTS PASSED\n";
}
} // namespace lbm
