#pragma once
#include <cmath>
#include <stdexcept>
#ifdef __CUDACC__
#define HD __host__ __device__
#else
#define HD
#endif
namespace fs_lbm {
using Real=double;
constexpr int Q=19;
enum Type { Gas=0, Liquid=1, Interface=2, Solid=3 };
struct Config {
    int nx=32,ny=32,nz=32,steps=1000,output_every=20,fill_height=0,side_gap=0,ledge_length=0,ledge_drop=0,pillar_gap=0,wall_spray_grace=0;
    Real tau=1.0,gravity=-1e-5,mach_limit=.1;
    bool dam=true,slip_walls=false,reconstruct_wall_gas=false,waterfall=false,pillar=false,trt=false,move_droplets=false,allow_one_spray_cell=false,repair_spray_fill=false,repair_connected_fill=false,merge_wall_spray=false;
    bool opposing_dams=false,slide=false,spiral=false;
    bool emptying_priority=false;
    bool allow_spray_clusters=false;
    bool allow_high_mach=false;
    int collision_offset=0;
    HD int reservoir_end() const { return pillar&&nx>ny?ny/3:nx/3; }
    HD int pillar_width() const { return ny/5; }
    HD int pillar_x() const { return ledge_end()+1+pillar_gap; }
    HD int ledge_height() const { return waterfall?nz/2:0; }
    HD int ledge_end() const { return ledge_length?ledge_length:reservoir_end(); }
    HD int drain_radius() const { return ny/6; }
    HD int drain_x() const { return ledge_end()+drain_radius()+2; }
    HD const char* scene_name() const {
        return spiral?"spiral":slide?"slide":opposing_dams?"collision":waterfall?"waterfall":dam?"dam":"tank";
    }
    HD Real ramp_surface(int x) const {
        if(slide&&x>ledge_end())x=ledge_end();
        return ledge_height()+.5-Real(ledge_drop)*(x-reservoir_end())/(ledge_end()-reservoir_end());
    }
    HD int ledge_top(int x) const {
        return ledge_drop&&x>reservoir_end()?int(ramp_surface(x)):ledge_height();
    }
    HD int initial_height() const { return fill_height?fill_height:spiral?16:waterfall?nz/6:nz/2; }
    int cells() const { return nx*ny*nz; }
    void validate() const {
        if(nx<8||ny<8||nz<8||nx>512||ny>512||nz>512||steps<0||output_every<1
           ||!std::isfinite(tau)||tau<=0.5||!std::isfinite(gravity)||gravity>0)
            throw std::invalid_argument("Dimensions 8..512, tau>0.5, gravity<=0, steps>=0, interval>=1 required");
        if(!std::isfinite(mach_limit)||mach_limit<=0||mach_limit>1)
            throw std::invalid_argument("Mach limit must be in (0, 1]");
        if(mach_limit>.18&&!allow_high_mach)
            throw std::invalid_argument("Mach limits above 0.18 require --allow-high-mach");
        if(wall_spray_grace<0)throw std::invalid_argument("Wall spray grace must be nonnegative");
        if(merge_wall_spray&&(!reconstruct_wall_gas||!move_droplets))
            throw std::invalid_argument("--merge-wall-spray requires wall reconstruction and droplet advection");
        if(reconstruct_wall_gas&&!slip_walls)
            throw std::invalid_argument("--reconstruct-wall-gas requires --slip-walls");
        if(fill_height<0||initial_height()>=nz-1-ledge_height())throw std::invalid_argument("Fill height must leave room for the ceiling");
        if(side_gap<0||side_gap>(ny-4)/2||(!dam&&side_gap))
            throw std::invalid_argument("Side gap requires a dam with at least two wet columns across its width");
        if(collision_offset<0||collision_offset>side_gap||(collision_offset&&!opposing_dams))
            throw std::invalid_argument("Collision offset must be within the side gap and requires --collision");
        if(ledge_length&&(!waterfall||ledge_length<reservoir_end()||ledge_length>nx-3))
            throw std::invalid_argument("Ledge length requires waterfall mode, must support the starting block, and must leave room for the drop");
        if(pillar_gap<0||pillar_gap>nx||(!pillar&&pillar_gap))
            throw std::invalid_argument("Pillar gap requires --pillar and must fit the tank");
        if(pillar&&(!waterfall||pillar_x()+pillar_width()>=nx-1))
            throw std::invalid_argument("Pillar requires a waterfall and downstream clearance");
        if(ledge_drop<0||(ledge_drop&&(!waterfall||ledge_drop>ledge_end()-reservoir_end()||ledge_drop>=ledge_height()-1)))
            throw std::invalid_argument("Ledge drop requires a dry extension and a slope no steeper than one cell per column");
        if(slide&&(!waterfall||pillar||ledge_drop<1||drain_radius()<2||drain_x()+drain_radius()>=nx-1))
            throw std::invalid_argument("Slide requires a sloped ledge, no pillar, and room beyond the ramp for the drain");
        if(spiral&&(nx<80||ny<80||nz<84||fill_height>17||side_gap||waterfall||pillar))
            throw std::invalid_argument("Spiral needs a grid of at least 80 x 80 x 84 and reservoir fill height up to 17");
    }
};
}
