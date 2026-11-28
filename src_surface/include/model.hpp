#pragma once
#include <cmath>
#include <cstddef>
#include <stdexcept>
#ifdef __CUDACC__
#define HD __host__ __device__
#else
#define HD
#endif
namespace surface {
using Real=double;
constexpr int Q=19;
enum Type { Gas=0, Liquid=1, Interface=2, Solid=3 };
struct Config {
    int nx=32,ny=32,nz=32,steps=1000,output_every=20;
    Real tau=1.0,gravity=-1e-5;
    bool dam=true;
    int cells() const { return nx*ny*nz; }
    void validate() const {
        if(nx<8||ny<8||nz<8||nx>512||ny>512||nz>512||steps<0||output_every<1
           ||!std::isfinite(tau)||tau<=0.5||!std::isfinite(gravity)||gravity>0)
            throw std::invalid_argument("Dimensions 8..512, tau>0.5, gravity<=0, steps>=0, interval>=1 required");
    }
};
HD inline int cx(int i){ const int a[Q]={0,1,-1,0,0,0,0,1,-1,1,-1,1,-1,1,-1,0,0,0,0};return a[i]; }
HD inline int cy(int i){ const int a[Q]={0,0,0,1,-1,0,0,1,-1,-1,1,0,0,0,0,1,-1,1,-1};return a[i]; }
HD inline int cz(int i){ const int a[Q]={0,0,0,0,0,1,-1,0,0,0,0,1,-1,-1,1,1,-1,-1,1};return a[i]; }
HD inline int opp(int i){return i==0?0:(i%2?i+1:i-1);}
HD inline Real w(int i){return i==0?1./3:(i<=6?1./18:1./36);}
HD inline bool wet(int t){return t==Liquid||t==Interface;}
HD inline Real bounded(Real a){return a<0?0:(a>1?1:a);}
HD inline Real eq(int i,Real r,Real x,Real y,Real z){
    Real cu=cx(i)*x+cy(i)*y+cz(i)*z;
    return w(i)*r*(1+3*cu+4.5*cu*cu-1.5*(x*x+y*y+z*z));
}
HD inline Real source(int i,Real x,Real y,Real z,Real fz,Real omega){
    return w(i)*(1-.5*omega)*(3*(cz(i)-z)+9*(cx(i)*x+cy(i)*y+cz(i)*z)*cz(i))*fz;
}
// All accesses use a solid outer shell; -1 denotes outside the allocated box.
HD inline int neighbor(int c,int i,const Config& cfg){
    int x=c%cfg.nx+cx(i),y=(c/cfg.nx)%cfg.ny+cy(i),z=c/(cfg.nx*cfg.ny)+cz(i);
    if(x<0||x>=cfg.nx||y<0||y>=cfg.ny||z<0||z>=cfg.nz)return -1;
    return x+cfg.nx*(y+cfg.ny*z);
}
HD inline bool wall(int c,const Config& cfg){
    int x=c%cfg.nx,y=(c/cfg.nx)%cfg.ny,z=c/(cfg.nx*cfg.ny);
    return x==0||y==0||z==0||x==cfg.nx-1||y==cfg.ny-1||z==cfg.nz-1;
}
HD inline bool occupied(int c,const Config& cfg){
    if(c<0||wall(c,cfg))return false;
    return c/(cfg.nx*cfg.ny)<=cfg.nz/2 && (!cfg.dam||c%cfg.nx<=cfg.nx/3);
}
// Population layout is direction-major; every pass writes only its own cell.
struct Grid {
    int n;
    Real *f,*post,*next,*mass,*mass_next,*rho,*ux,*uy,*uz,*excess;
    int *type,*proposal,*planned,*recipients;
    HD std::size_t at(int i,int c) const{return std::size_t(i)*n+c;}
};
HD inline void initialize(int c,Grid g,Config cfg){
    int t=Gas;
    if(wall(c,cfg))t=Solid;
    else if(occupied(c,cfg)){
        t=Liquid;
        for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);if(b>=0&&!wall(b,cfg)&&!occupied(b,cfg))t=Interface;}
    }
    g.type[c]=t;g.mass[c]=t==Liquid?1:(t==Interface?.5:0);
    for(int i=0;i<Q;++i)g.f[g.at(i,c)]=eq(i,1,0,0,wet(t)?-.5*cfg.gravity:0);
}
HD inline void moments(int c,Grid g,Config cfg,const Real* f){
    Real r=0,x=0,y=0,z=0;
    for(int i=0;i<Q;++i){Real v=f[g.at(i,c)];r+=v;x+=v*cx(i);y+=v*cy(i);z+=v*cz(i);}
    g.rho[c]=r;g.ux[c]=x/r;g.uy[c]=y/r;g.uz[c]=z/r+.5*cfg.gravity;
}
HD inline void collide(int c,Grid g,Config cfg){
    if(!wet(g.type[c]))return;
    moments(c,g,cfg,g.f);
    Real r=g.rho[c],x=g.ux[c],y=g.uy[c],z=g.uz[c],omega=1/cfg.tau;
    for(int i=0;i<Q;++i){Real f=g.f[g.at(i,c)];g.post[g.at(i,c)]=f-omega*(f-eq(i,r,x,y,z))+source(i,x,y,z,r*cfg.gravity,omega);}
}
HD inline void transport(int c,Grid g,Config cfg){
    g.mass_next[c]=g.mass[c];
    if(!wet(g.type[c])){for(int i=0;i<Q;++i)g.next[g.at(i,c)]=g.f[g.at(i,c)];return;}
    Real dm=0;
    for(int i=0;i<Q;++i){
        int b=neighbor(c,opp(i),cfg); // incoming direction i
        int bt=b<0?Solid:g.type[b];
        Real outgoing=g.post[g.at(opp(i),c)],incoming;
        if(bt==Solid)incoming=outgoing;
        else if(bt==Gas){
            // Atmospheric rho=1 (p=1/3), zero surface tension. Reconstruct missing PDFs.
            incoming=eq(i,1,g.ux[c],g.uy[c],g.uz[c])+eq(opp(i),1,g.ux[c],g.uy[c],g.uz[c])-outgoing;
        }else{
            incoming=g.post[g.at(i,b)];
            Real factor=1;
            if(g.type[c]==Interface&&bt==Interface)
                factor=.5*(bounded(g.mass[c]/g.rho[c])+bounded(g.mass[b]/g.rho[b]));
            dm+=factor*(incoming-outgoing);
        }
        g.next[g.at(i,c)]=incoming;
    }
    g.mass_next[c]+=dm;
}
HD inline void propose(int c,Grid g,Config cfg){
    int t=g.type[c];g.proposal[c]=t;
    if(!wet(t))return;
    moments(c,g,cfg,g.next);
    if(t==Interface){
        // Hysteresis avoids flag chatter; temporary over/underfill is retained, not discarded.
        if(g.mass_next[c]>1.001*g.rho[c])g.proposal[c]=Liquid;
        else if(g.mass_next[c]<-.001*g.rho[c])g.proposal[c]=Gas;
        else {
            // Remove under-resolved interface fringes before they detach and
            // accelerate in place. Conversion still uses conservative excess
            // redistribution; without a recipient finalize defers conversion.
            bool liquid=false,interface_neighbor=false;
            for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);if(b<0)continue;
                liquid|=g.type[b]==Liquid;
                interface_neighbor|=g.type[b]==Interface;
            }
            if(!liquid&&interface_neighbor&&g.mass_next[c]<.5*g.rho[c])g.proposal[c]=Gas;
        }
    }
}
HD inline void topology(int c,Grid g,Config cfg){
    int t=g.type[c],p=g.proposal[c];
    bool filled=false,emptied=false;
    for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);if(b<0)continue;
        filled|=g.type[b]==Interface&&g.proposal[b]==Liquid;
        emptied|=g.type[b]==Interface&&g.proposal[b]==Gas;
    }
    /*Temporary replacement
    if((t==Gas&&filled)||(t==Liquid&&emptied)
       ||(t==Interface&&((p==Liquid&&emptied)||(p==Gas&&filled))))p=Interface;*/

    // Give emptying priority over filling to prevent mutual cancellation.
    if ((t == Gas && filled)
        || (t == Liquid && emptied)
        || (t == Interface && p == Liquid && emptied)) {
        p = Interface;
    }
    
    g.planned[c]=p;
}
HD inline void refill(int c,Grid g,Config cfg){
    if(g.type[c]!=Gas||g.planned[c]!=Interface)return;
    Real r=0,x=0,y=0,z=0,count=0;
    for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);if(b>=0&&wet(g.type[b])){
        // Read streamed populations, not macroscopic arrays being updated by this pass.
        Real br=0,bx=0,by=0,bz=0;
        for(int j=0;j<Q;++j){Real f=g.next[g.at(j,b)];br+=f;bx+=f*cx(j);by+=f*cy(j);bz+=f*cz(j);}
        r+=br;x+=bx/br;y+=by/br;z+=bz/br+.5*cfg.gravity;++count;
    }}
    if(count==0){r=1;count=1;}
    r/=count;x/=count;y/=count;z/=count;
    // Store raw momentum compatible with half-force physical velocity.
    for(int i=0;i<Q;++i)g.next[g.at(i,c)]=eq(i,r,x,y,z-.5*cfg.gravity);
    g.rho[c]=r;g.ux[c]=x;g.uy[c]=y;g.uz[c]=z;
}
HD inline void excess(int c,Grid g,Config cfg){
    g.excess[c]=0;g.recipients[c]=0;
    if(g.type[c]!=Interface||g.planned[c]==Interface)return;
    for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);if(b>=0&&g.planned[b]==Interface)++g.recipients[c];}
    // Positive-mass cleanup is optional. Account for ALL proposed donations
    // using immutable plans before allowing it, so simultaneous cleanup cannot
    // overfill a shared recipient. Normal over/underfill conversions keep their
    // original behavior. A deferred cleanup retains every bit of its mass.
    if(g.planned[c]==Gas&&g.mass_next[c]>0&&g.recipients[c]){
        for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);if(b<0||g.planned[b]!=Interface)continue;
            Real upper=g.mass_next[b];
            for(int j=1;j<Q;++j){int d=neighbor(b,j,cfg);
                if(d<0||g.type[d]!=Interface||g.planned[d]==Interface)continue;
                Real donation=g.mass_next[d]-(g.planned[d]==Liquid?g.rho[d]:0);
                if(donation<=0)continue;
                int count=0;for(int k=1;k<Q;++k){int r=neighbor(d,k,cfg);if(r>=0&&g.planned[r]==Interface)++count;}
                if(count)upper+=donation/count;
            }
            if(upper>1.2*g.rho[b]){g.recipients[c]=0;return;}
        }
    }
    // With no eligible recipient, postpone the conversion and retain its mass.
    if(g.recipients[c])g.excess[c]=g.mass_next[c]-(g.planned[c]==Liquid?g.rho[c]:0);
}
HD inline void finalize(int c,Grid g,Config cfg){
    int t=g.planned[c];Real m=g.mass_next[c];
    if(g.type[c]==Interface&&t!=Interface){
        if(!g.recipients[c])t=Interface;
        else m-=g.excess[c];
    }
    if(g.planned[c]==Interface)for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);
        if(b>=0&&g.recipients[b])m+=g.excess[b]/g.recipients[b];
    }
    // Final writes are to separate arrays from those used by neighbor decisions.
    g.type[c]=t;g.mass[c]=m;
}
} // namespace surface
#undef HD
