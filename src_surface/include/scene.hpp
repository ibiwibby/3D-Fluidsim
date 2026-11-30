#pragma once
#include "config.hpp"
namespace surface {
HD inline bool wall(int c,const Config& cfg){
    int x=c%cfg.nx,y=(c/cfg.nx)%cfg.ny,z=c/(cfg.nx*cfg.ny);
    return x==0||y==0||z==0||x==cfg.nx-1||y==cfg.ny-1||z==cfg.nz-1;
}
HD inline bool ledge(int c,const Config& cfg){
    if(!cfg.waterfall)return false;
    int x=c%cfg.nx,z=c/(cfg.nx*cfg.ny);
    // Fill the vertical riser between consecutive treads.
    if(x>cfg.ledge_end()){
        if(!cfg.slide)return false;
        const int y=(c/cfg.nx)%cfg.ny,dx=x-cfg.drain_x();
        const int dy=2*y-(cfg.ny-1),radius=cfg.drain_radius();
        return z==cfg.ledge_top(x)&&4*dx*dx+dy*dy>4*radius*radius;
    }
    int bottom=cfg.ledge_top(x<cfg.ledge_end()?x+1:x);
    return z>=bottom&&z<=cfg.ledge_top(x);
}
HD inline bool pillar_cell(int c,const Config& cfg){
    if(!cfg.pillar)return false;
    int x=c%cfg.nx,y=(c/cfg.nx)%cfg.ny,z=c/(cfg.nx*cfg.ny);
    int width=cfg.pillar_width(),left=(cfg.ny-width)/2;
    return x>=cfg.pillar_x()&&x<cfg.pillar_x()+width&&y>=left&&y<left+width&&z>=1&&z<=cfg.nz/3;
}
struct SpiralSite {
    Real radius, angle;
    int z;
    HD Real deck(const Config& cfg,int turn) const {
        const Real travel=turn+angle-.27;
        const Real drop=travel>0?travel*(cfg.nz-31)/1.73:0;
        const Real radial=(radius<33?radius-15:18)/18;
        // An outward crossfall leads into the narrow overflow on turn one.
        const Real spill=turn==0?1-fabs(angle-.855)/.055:0;
        const Real bank=(3-5*(spill>0?spill:0))*radial;
        return cfg.nz-24-drop+bank;
    }
    HD int floor(const Config& cfg,int turn) const {return int(deck(cfg,turn));}
};
HD inline SpiralSite spiral_site(int c,const Config& cfg){
    const Real x=c%cfg.nx-(cfg.nx-1)*.5,y=(c/cfg.nx)%cfg.ny-(cfg.ny-1)*.5;
    Real angle=atan2(y,x)/6.283185307179586;
    if(angle<0)angle+=1;
    return {sqrt(x*x+y*y),angle,c/(cfg.nx*cfg.ny)};
}
HD inline bool spiral_solid(const SpiralSite& s,const Config& cfg){
    const Real r=s.radius,a=s.angle;
    if(r<13||r>37)return false;
    for(int turn=0;turn<2;++turn){
        const int h=s.floor(cfg,turn);
        const bool reservoir=turn==0&&a<.30;
        const bool spill=turn==0&&a>.84&&a<.87;
        if(reservoir){
            const Real transition=a>.265?2*(a-.265)/.035:0;
            if(r<=35&&s.z>=h-2&&s.z<=h)return true;
            if(r<=35&&(r<15+transition||r>33-transition||a<.025)&&s.z>h&&s.z<=h+20)return true;
        }
        if(r<15)continue;
        if(r>33){
            if(spill&&s.z>=h-1&&s.z<=h)return true;
            continue;
        }
        if(s.z>=h-2&&s.z<=h)return true;
        if(s.z<=h)continue;
        const int rise=s.z-h;
        if(r<17&&rise<=(reservoir?0:17))return true;
        if(r>31&&rise<=(reservoir?0:spill?1:14))return true;
    }
    return false;
}
HD inline int solid_type(int c,const Config& cfg){
    return wall(c,cfg)?1:pillar_cell(c,cfg)?3:
        (cfg.spiral?spiral_solid(spiral_site(c,cfg),cfg):ledge(c,cfg))?2:0;
}
HD inline bool occupied(int c,const Config& cfg){
    if(c<0||wall(c,cfg))return false;
    if(cfg.spiral){
        const auto s=spiral_site(c,cfg);
        if(s.radius<15||s.radius>33||s.angle<.025||s.angle>=.26)return false;
        const int depth=s.z-s.floor(cfg,0);
        return depth>0&&depth<=cfg.initial_height();
    }
    const int x=c%cfg.nx;
    int y=(c/cfg.nx)%cfg.ny;
    if(cfg.collision_offset)y+=x<cfg.nx/2?cfg.collision_offset:-cfg.collision_offset;
    if(y<=cfg.side_gap||y>=cfg.ny-1-cfg.side_gap)return false;
    int z=c/(cfg.nx*cfg.ny)-cfg.ledge_height();
    const bool reservoir=x<=cfg.reservoir_end()||(cfg.opposing_dams&&x>=cfg.nx-1-cfg.reservoir_end());
    return z>0&&z<=cfg.initial_height()&&(!cfg.dam||reservoir);
}
}
