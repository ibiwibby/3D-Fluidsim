#pragma once
#include "scene.hpp"
#include <cstddef>
namespace fs_lbm {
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
// Mirror the link about the contacted wall planes. The source stays at the
// destination's wall-normal coordinates and moves only along the wall.
HD inline int slip_source(int b,int i,Config cfg,int& direction){
    int x=b%cfg.nx,y=(b/cfg.nx)%cfg.ny,z=b/(cfg.nx*cfg.ny);
    int dx=cx(i),dy=cy(i),dz=cz(i);
    if(x==0||x==cfg.nx-1){x+=dx;dx=-dx;}
    if(y==0||y==cfg.ny-1){y+=dy;dy=-dy;}
    if(z==0||z==cfg.nz-1){z+=dz;dz=-dz;}
    for(int j=1;j<Q;++j)if(cx(j)==dx&&cy(j)==dy&&cz(j)==dz){direction=j;break;}
    return x+cfg.nx*(y+cfg.ny*z);
}
// Population layout is direction-major; every pass writes only its own cell.
struct Grid {
    int n;
    Real *f,*post,*next,*mass,*mass_next,*rho,*ux,*uy,*uz,*excess;
    int *type,*proposal,*planned,*recipients;
    Real *droplet_x,*droplet_y,*droplet_z;
    int *droplet_leader,*droplet_next;
    HD std::size_t at(int i,int c) const{return std::size_t(i)*n+c;}
};
inline constexpr int detached_spray_cluster_limit=4;

// Walk all D3Q19 links, including across members moving below the bulk limit.
HD inline bool is_detached_spray_cluster(int site,const Grid& g,const Config& cfg){
    if(g.type[site]!=Interface||!(g.mass[site]>0))return false;
    int cells[detached_spray_cluster_limit]={site};
    int count=1;
    for(int member=0;member<count;++member){
        for(int i=1;i<Q;++i){
            const int b=neighbor(cells[member],i,cfg);
            if(b<0)return false;
            if(g.type[b]==Gas)continue;
            if(g.type[b]!=Interface||!(g.mass[b]>0))return false;
            bool known=false;
            for(int j=0;j<count;++j)if(cells[j]==b){known=true;break;}
            if(known)continue;
            if(count==detached_spray_cluster_limit)return false;
            cells[count++]=b;
        }
    }
    return true;
}

HD inline Real interpolate_reflection(int c,int i,Grid g,const Config& cfg,Real outgoing,Real from,Real to){
    if(from<=0||to>0)return outgoing;
    Real q=from/(from-to);
    if(q>=.5)return (outgoing+(2*q-1)*g.post[g.at(i,c)])/(2*q);
    int inner=neighbor(c,i,cfg);
    if(inner<0||!wet(g.type[inner]))return outgoing;
    return 2*q*outgoing+(1-2*q)*g.post[g.at(opp(i),inner)];
}
// Interpolated bounce-back on links crossing the continuous ramp face.
HD inline Real ramp_reflection(int c,int b,int i,Grid g,const Config& cfg,Real outgoing){
    int x=c%cfg.nx,bx=b%cfg.nx;
    if(x<cfg.reservoir_end()||bx<cfg.reservoir_end()||(!cfg.slide&&(x>cfg.ledge_end()||bx>cfg.ledge_end())))return outgoing;
    int layer=cfg.nx*cfg.ny;
    Real from=c/layer-cfg.ramp_surface(x),to=b/layer-cfg.ramp_surface(bx);
    if(from< -1){from=-1-from;to=-1-to;}
    return interpolate_reflection(c,i,g,cfg,outgoing,from,to);
}
HD inline Real spiral_reflection(int c,int b,int i,Grid g,const Config& cfg,Real outgoing){
    const auto fluid=spiral_site(c,cfg),solid=spiral_site(b,cfg);
    if(fluid.radius<17||fluid.radius>31||solid.radius<17||solid.radius>31
       ||fabs(fluid.angle-solid.angle)>.5)return outgoing;
    for(int turn=0;turn<2;++turn){
        const Real from=fluid.z-fluid.deck(cfg,turn),to=solid.z-solid.deck(cfg,turn);
        if(from>0&&from<2&&to<=0&&to>=-2)
            return interpolate_reflection(c,i,g,cfg,outgoing,from,to);
    }
    return outgoing;
}
HD inline void initialize(int c,Grid g,Config cfg){
    int t=Gas;
    if(solid_type(c,cfg))t=Solid;
    else if(occupied(c,cfg)){
        t=Liquid;
        for(int i=1;i<Q;++i){int b=neighbor(c,i,cfg);if(b>=0&&!solid_type(b,cfg)&&!occupied(b,cfg))t=Interface;}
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
    if(!cfg.trt){
        for(int i=0;i<Q;++i){Real f=g.f[g.at(i,c)];g.post[g.at(i,c)]=f-omega*(f-eq(i,r,x,y,z))+source(i,x,y,z,r*cfg.gravity,omega);}
        return;
    }
    // Relax the symmetric part at the viscosity rate and the antisymmetric
    // part at unit rate. Split the forcing into the same two parities.
    const Real force=r*cfg.gravity;
    const Real f0=g.f[g.at(0,c)];
    g.post[g.at(0,c)]=f0-omega*(f0-eq(0,r,x,y,z))+source(0,x,y,z,force,omega);
    for(int i=1;i<Q;i+=2){
        const int j=opp(i);
        const Real fi=g.f[g.at(i,c)],fj=g.f[g.at(j,c)];
        const Real ei=eq(i,r,x,y,z),ej=eq(j,r,x,y,z);
        const Real si=source(i,x,y,z,force,0),sj=source(j,x,y,z,force,0);
        const Real even=.5*(fi+fj-omega*(fi+fj-ei-ej)+(1-.5*omega)*(si+sj));
        const Real odd=.5*(ei-ej+.5*(si-sj));
        g.post[g.at(i,c)]=even+odd;
        g.post[g.at(j,c)]=even-odd;
    }
}
HD inline void transport(int c,Grid g,Config cfg){
    g.mass_next[c]=g.mass[c];
    if(!wet(g.type[c])){for(int i=0;i<Q;++i)g.next[g.at(i,c)]=g.f[g.at(i,c)];return;}
    Real dm=0,ramp_flux=0;
    for(int i=0;i<Q;++i){
        int b=neighbor(c,opp(i),cfg); // incoming direction i
        int bt=b<0?Solid:g.type[b];
        int direction=i;
        if(cfg.slip_walls&&bt==Solid&&b>=0&&((!cfg.waterfall&&!cfg.spiral)||wall(b,cfg))){
            int reflected=slip_source(b,i,cfg,direction);
            // A specular link can originate in gas at the contact line.
            // Apply the atmospheric reconstruction to that missing population.
            const int reflected_type=g.type[reflected];
            if(wet(reflected_type)||(cfg.reconstruct_wall_gas&&reflected_type==Gas)){
                b=reflected;bt=reflected_type;
            }
        }
        Real outgoing=g.post[g.at(opp(i),c)],incoming;
        if(bt==Solid){
            incoming=cfg.ledge_drop&&b>=0&&ledge(b,cfg)&&!wall(b,cfg)?
                ramp_reflection(c,b,i,g,cfg,outgoing):outgoing;
            if(cfg.spiral&&b>=0&&!wall(b,cfg))incoming=spiral_reflection(c,b,i,g,cfg,outgoing);
            ramp_flux+=incoming-outgoing;
        }
        else if(bt==Gas){
            // Atmospheric rho=1 (p=1/3), zero surface tension. Reconstruct missing PDFs.
            incoming=eq(i,1,g.ux[c],g.uy[c],g.uz[c])+eq(opp(i),1,g.ux[c],g.uy[c],g.uz[c])-outgoing;
        }else{
            incoming=g.post[g.at(direction,b)];
            Real factor=1;
            if(g.type[c]==Interface&&bt==Interface)
                factor=.5*(bounded(g.mass[c]/g.rho[c])+bounded(g.mass[b]/g.rho[b]));
            dm+=factor*(incoming-outgoing);
        }
        g.next[g.at(i,c)]=incoming;
    }
    // Close the net population flux through the impermeable ramp.
    // Balance interpolated reflection in the zero-momentum rest population.
    g.next[g.at(0,c)]-=ramp_flux;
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
        bool filling=g.type[b]==Interface&&g.proposal[b]==Liquid;
        bool emptying=g.type[b]==Interface&&g.proposal[b]==Gas;
        // Adjacent fill and empty proposals cannot both convert. Keep the
        // less out-of-bounds cell as interface, breaking ties in favor of fill.
        if(!cfg.emptying_priority&&t==Interface&&p==Gas&&filling)
            filling=g.mass_next[b]/g.rho[b]-1>=-g.mass_next[c]/g.rho[c];
        if(!cfg.emptying_priority&&t==Interface&&p==Liquid&&emptying)
            emptying=-g.mass_next[b]/g.rho[b]>g.mass_next[c]/g.rho[c]-1;
        filled|=filling;
        emptied|=emptying;
    }
    if((t==Gas&&filled)||(t==Liquid&&emptied)
       ||(t==Interface&&((p==Liquid&&emptied)||(!cfg.emptying_priority&&p==Gas&&filled))))p=Interface;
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
} // namespace fs_lbm
#undef HD
