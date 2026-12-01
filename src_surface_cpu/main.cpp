// Serial port of src_surface/main.cu; numerical model and output headers are shared.
#include "model.hpp"
#include "output.hpp"
#include "benchmark.hpp"
#include "serial_runtime.hpp"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <limits>
#include <type_traits>
using namespace fs_lbm;
#define CPU_CHECK(call) do { if(!(call))throw std::runtime_error(std::string(#call)+": host memory operation failed"); } while(0)
#define KERNEL(name) void k_##name(int x,Grid g,Config c){if(x<g.n)name(x,g,c);}
KERNEL(initialize) KERNEL(collide) KERNEL(transport) KERNEL(propose) KERNEL(topology) KERNEL(refill) KERNEL(excess) KERNEL(finalize)
// Translate components of one or two interface cells through nearby gas.
// The ordinary free-surface update resumes when the component contacts liquid or a wall.
constexpr int droplet_interval=8;
constexpr int unsupported_droplet=-2;
constexpr int single_droplet=-1;
bool beside_vertical_wall(int x,const Config& c){
    const int xx=x%c.nx, yy=(x/c.nx)%c.ny;
    return xx==1||xx==c.nx-2||yy==1||yy==c.ny-2;
}
bool in_wall_layer(int x,const Config& c){
    const int xx=x%c.nx,yy=(x/c.nx)%c.ny;
    return xx<=2||xx>=c.nx-3||yy<=2||yy>=c.ny-3;
}
bool spray_wall(int cell,const Config& c){
    if(!wall(cell,c))return c.spiral;
    const int z=cell/(c.nx*c.ny);
    return z>0&&z<c.nz-1;
}
bool trace_interface(int x,const Grid& g){
    return g.type[x]==Interface&&g.rho[x]>0&&g.mass[x]<=.1*g.rho[x];
}
bool spray_destination(int donor,int dest,const Grid& g,const Config& c){
    if(dest<0)return false;
    if(g.type[dest]==Gas)return true;
    return c.merge_wall_spray&&trace_interface(dest,g)
        &&(g.mass[dest]>=0||(g.mass[donor]>=.5&&g.mass[dest]>=-.05*g.rho[dest]))
        &&g.droplet_leader[dest]==unsupported_droplet
        &&g.mass[donor]+g.mass[dest]<=1.2*g.rho[donor];
}
int detached_partner(int x,const Grid& g,const Config& c){
    const bool wall_merge=c.merge_wall_spray&&beside_vertical_wall(x,c);
    if((g.type[x]!=Interface&&!(wall_merge&&g.type[x]==Liquid))||g.mass[x]<=0)
        return unsupported_droplet;
    if(c.merge_wall_spray&&in_wall_layer(x,c)&&trace_interface(x,g))return unsupported_droplet;
    int partner=single_droplet;
    for(int i=1;i<Q;++i){
        const int b=neighbor(x,i,c);
        if(b<0)return unsupported_droplet;
        if(g.type[b]==Liquid&&!(wall_merge&&beside_vertical_wall(b,c)))return unsupported_droplet;
        if(g.type[b]==Solid){
            if(!c.reconstruct_wall_gas||!spray_wall(b,c))
                return unsupported_droplet;
        }
        if(wet(g.type[b])){
            if(wall_merge&&trace_interface(b,g))continue;
            if(partner>=0||g.mass[b]<=0)return unsupported_droplet;
            partner=b;
        }
    }
    return partner;
}
constexpr int wall_cluster_limit=4;
int small_spray_cluster(int x,const Grid& g,const Config& c,int (&cells)[wall_cluster_limit]){
    if(!wet(g.type[x])||g.mass[x]<=0||trace_interface(x,g))return 0;
    int count=1;

    cells[0]=x;
    for(int member=0;member<count;++member){
        const int a=cells[member];

        for(int i=1;i<Q;++i){
            const int b=neighbor(a,i,c);
            if(b<0)return 0;
            if(g.type[b]==Solid){
                if(!spray_wall(b,c))return 0;
            }
            if(!wet(g.type[b])||trace_interface(b,g))continue;
            bool present=false;
            for(int j=0;j<count;++j)present|=cells[j]==b;
            if(present)continue;
            if(count==wall_cluster_limit||g.mass[b]<=0)return 0;
            cells[count++]=b;
        }
    }
    return count;
}
void droplet_moments(int x,const Grid& g,const Config& c,Real& rho,Real& ux,Real& uy,Real& uz){
    rho=ux=uy=uz=0;
    for(int i=0;i<Q;++i){
        const Real f=g.f[g.at(i,x)];
        rho+=f;ux+=f*cx(i);uy+=f*cy(i);uz+=f*cz(i);
    }
    if(rho>0){ux/=rho;uy/=rho;uz=uz/rho+.5*c.gravity;}
}
void integrate_droplets(int x,Grid g,Config c){
    if(x>=g.n)return;
    int members[wall_cluster_limit];
    int count=c.merge_wall_spray?small_spray_cluster(x,g,c,members):0;
    if(!count){
        const int partner=detached_partner(x,g,c);
        if(partner!=unsupported_droplet&&(partner<0||detached_partner(partner,g,c)==x)){
            members[count++]=x;
            if(partner>=0)members[count++]=partner;
        }
    }
    int leader=unsupported_droplet,next=-1;
    if(count){
        leader=members[0];
        for(int i=0;i<count;++i){
            if(members[i]<leader)leader=members[i];
            if(members[i]>x&&(next<0||members[i]<next))next=members[i];
        }
    }
    g.droplet_leader[x]=leader;
    g.droplet_next[x]=next;
    if(leader!=x){
        g.droplet_x[x]=g.droplet_y[x]=g.droplet_z[x]=0;
        return;
    }
    Real rho,ux,uy,uz;
    droplet_moments(x,g,c,rho,ux,uy,uz);
    if(rho<=0)return;
    Real total_mass=g.mass[x];
    for(int i=0;i<count;++i){
        const int member=members[i];
        if(member==x)continue;
        Real other_rho,other_x,other_y,other_z;
        droplet_moments(member,g,c,other_rho,other_x,other_y,other_z);
        if(other_rho<=0)return;
        total_mass+=g.mass[member];
        const Real share=g.mass[member]/total_mass;
        ux+=share*(other_x-ux);uy+=share*(other_y-uy);uz+=share*(other_z-uz);
    }
    g.droplet_x[x]+=droplet_interval*ux;
    g.droplet_y[x]+=droplet_interval*uy;
    g.droplet_z[x]+=droplet_interval*uz;
}
void propose_droplets(int x,Grid g,Config c){
    if(x>=g.n)return;
    g.proposal[x]=-1;
    const int leader=g.droplet_leader[x];
    if(leader==unsupported_droplet)return;
    const Real displacement[]={g.droplet_x[leader],g.droplet_y[leader],g.droplet_z[leader]};
    Real largest=0;
    for(int axis=0;axis<3;++axis){
        const Real amount=fabs(displacement[axis]);
        if(amount<1||amount<=largest)continue;
        const int direction=2*axis+(displacement[axis]>0?1:2);
        bool clear=true;
        for(int member=leader;member>=0;member=g.droplet_next[member]){
            if(!spray_destination(member,neighbor(member,direction,c),g,c)){
                clear=false;
                break;
            }
        }
        if(clear){
            largest=amount;
            g.proposal[x]=neighbor(x,direction,c);
        }
    }
}
void claim_droplets(int x,Grid g,Config c){
    if(x>=g.n)return;
    g.planned[x]=-1;
    if(g.type[x]!=Gas&&!(c.merge_wall_spray&&g.droplet_leader[x]==unsupported_droplet
                         &&trace_interface(x,g)))return;
    // Resolve competing requests deterministically before copying any populations.
    for(int i=1;i<=6;++i){
        const int b=neighbor(x,i,c);
        if(b>=0&&g.proposal[b]==x&&(g.planned[x]<0||b<g.planned[x]))g.planned[x]=b;
    }
}
bool droplet_move_accepted(int donor,const Grid& g){
    const int leader=g.droplet_leader[donor];
    if(leader<0||g.proposal[donor]<0)return false;
    for(int member=leader;member>=0;member=g.droplet_next[member]){
        const int dest=g.proposal[member];
        if(dest<0||g.planned[dest]!=member)return false;
    }
    return true;
}
void receive_droplets(int x,Grid g,Config c){
    if(x>=g.n)return;
    const int donor=g.planned[x];
    if(donor<0||!droplet_move_accepted(donor,g))return;
    // A receiving cell has no outgoing proposal. A trace film can receive
    // a droplet by combining the two normalized distributions by liquid mass.
    const int leader=g.droplet_leader[donor];
    if(g.type[x]==Gas){
        g.mass[x]=g.mass[donor];
        Real rho=0;
        for(int i=0;i<Q;++i){
            const Real value=g.f[g.at(i,donor)];
            g.f[g.at(i,x)]=value;
            rho+=value;
        }
        g.rho[x]=rho;
    }else{
        const Real original_mass=g.mass[x], moved_mass=g.mass[donor];
        const Real total=original_mass+moved_mass;
        Real original_rho=0,moved_rho=0;
        for(int i=0;i<Q;++i){
            original_rho+=g.f[g.at(i,x)];
            moved_rho+=g.f[g.at(i,donor)];
        }
        const Real rho=(original_mass*original_rho+moved_mass*moved_rho)/total;
        const Real original_weight=rho*original_mass/(total*original_rho);
        const Real moved_weight=rho*moved_mass/(total*moved_rho);
        for(int i=0;i<Q;++i)
            g.f[g.at(i,x)]=original_weight*g.f[g.at(i,x)]+moved_weight*g.f[g.at(i,donor)];
        g.mass[x]=total;
        g.rho[x]=rho;
    }
    const int layer=c.nx*c.ny;
    g.droplet_x[x]=g.droplet_x[leader]-(x%c.nx-donor%c.nx);
    g.droplet_y[x]=g.droplet_y[leader]-((x/c.nx)%c.ny-(donor/c.nx)%c.ny);
    g.droplet_z[x]=g.droplet_z[leader]-(x/layer-donor/layer);
}
void commit_droplets(int x,Grid g){
    if(x>=g.n)return;
    if(g.planned[x]>=0&&droplet_move_accepted(g.planned[x],g))g.type[x]=Interface;
    else if(droplet_move_accepted(x,g)){
        g.type[x]=Gas;
        g.mass[x]=0;
    }
}

void validate(int x,Grid g,Config c,int* error){
    if(x>=g.n)return;
    if(!isfinite(g.mass[x]))serial_exchange(error,1);
    if(!wet(g.type[x]))return;
    Real r=0,mx=0,my=0,mz=0;
    for(int i=0;i<Q;++i){Real f=g.f[g.at(i,x)];if(!isfinite(f)||f< -1e-12)serial_exchange(error,2);r+=f;mx+=f*cx(i);my+=f*cy(i);mz+=f*cz(i);}
    if(!isfinite(r)||r<=0){serial_exchange(error,3);return;}
    Real ux=mx/r,uy=my/r,uz=mz/r+.5*c.gravity;
    const Real mach2=3*(ux*ux+uy*uy+uz*uz);
    if(!isfinite(mach2)||mach2>=c.mach_limit*c.mach_limit){
        const bool spray_candidate=g.type[x]==Interface&&g.mass[x]>0&&mach2<.18*.18;
        const bool cluster_spray=c.allow_spray_clusters&&spray_candidate&&is_detached_spray_cluster(x,g,c);
        bool spray=!c.allow_spray_clusters&&c.allow_one_spray_cell&&spray_candidate;
        int interface_neighbors=0;
        if(spray)for(int i=1;i<Q;++i){
            const int b=neighbor(x,i,c);
            const int t=b<0?Solid:g.type[b];
            if(t==Solid||t==Liquid||(t==Interface&&++interface_neighbors>1)){
                spray=false;
                break;
            }
        }
        if(cluster_spray){
            serial_add(error+1,1);
        }else if(spray){
            if(serial_add(error+1,1)>=1)serial_exchange(error,4);
        }else{
            bool wall_spray=c.wall_spray_grace>0&&g.mass[x]>0
                &&mach2<.12*.12&&(c.merge_wall_spray||beside_vertical_wall(x,c));
            int spray_leader=x;
            if(wall_spray&&c.merge_wall_spray){
                int members[wall_cluster_limit];
                const int count=small_spray_cluster(x,g,c,members);
                wall_spray=count>0;
                for(int i=0;i<count;++i)if(members[i]<spray_leader)spray_leader=members[i];
            }else if(g.type[x]!=Interface)wall_spray=false;
            int wet_neighbors=0;
            if(wall_spray&&!c.merge_wall_spray)for(int i=1;i<Q;++i){
                const int b=neighbor(x,i,c);
                const int t=b<0?Solid:g.type[b];
                if(t==Liquid||(t==Solid&&(b<0||!wall(b,c)))
                   ||(t==Interface&&!trace_interface(b,g)&&++wet_neighbors>1)){
                    wall_spray=false;
                    break;
                }
            }
            const int xx=x%c.nx,yy=(x/c.nx)%c.ny;
            const bool near_side=xx<=2||xx>=c.nx-3||yy<=2||yy>=c.ny-3;
            const bool trace_film=c.wall_spray_grace>0&&g.type[x]==Interface&&near_side
                &&g.mass[x]>0&&g.mass[x]<=.001*r&&mach2<.11*.11;
            if(!wall_spray&&c.merge_wall_spray&&c.wall_spray_grace>0
               &&g.mass[x]>=0&&trace_interface(x,g)&&mach2<.11*.11){
                for(int i=1;i<Q&&!wall_spray;++i){
                    const int b=neighbor(x,i,c);
                    if(b<0)continue;
                    int members[wall_cluster_limit];
                    const int count=small_spray_cluster(b,g,c,members);
                    if(!count)continue;
                    spray_leader=members[0];
                    for(int j=1;j<count;++j)if(members[j]<spray_leader)spray_leader=members[j];
                    wall_spray=true;
                }
            }
            if(wall_spray){
                serial_add(error+2,1);
                const int existing=serial_compare_exchange(error+4,0,spray_leader+1);
                if(existing&&existing!=spray_leader+1)serial_exchange(error,4);
            }else if(trace_film){
                if(serial_add(error+3,1)>=8)serial_exchange(error,4);
            }else serial_exchange(error,4);
        }
    }
    if(g.type[x]==Liquid)for(int i=1;i<Q;++i){int b=neighbor(x,i,c);if(b>=0&&g.type[b]==Gas)serial_exchange(error,5);}
    // Large unhandled overfill/underfill signals interface failure; never silently clip mass.
    if(g.type[x]==Interface&&(g.mass[x]/r<-.25||g.mass[x]/r>1.25))serial_exchange(error,6);
}
class Simulation {
    const int threads;
    std::vector<void*> allocations;
    template<class T> T* alloc(std::size_t n){T* ptr=nullptr;CPU_CHECK(host_allocate(reinterpret_cast<void**>(&ptr),n*sizeof(T)));allocations.push_back(ptr);return ptr;}
public:
    Config c;Grid g{};int* error=nullptr;int completed_steps=0,spray_exception_steps=0,spray_fill_repairs=0,connected_fill_repairs=0,wall_spray_streak=0,wall_spray_steps=0;
    explicit Simulation(Config cfg,int thread_count=1):threads(thread_count),c(cfg){
        c.validate();g.n=c.cells();
        try{
            g.f=alloc<Real>(std::size_t(Q)*g.n);g.post=alloc<Real>(std::size_t(Q)*g.n);g.next=alloc<Real>(std::size_t(Q)*g.n);
            g.mass=alloc<Real>(g.n);g.mass_next=alloc<Real>(g.n);g.rho=alloc<Real>(g.n);
            g.ux=alloc<Real>(g.n);g.uy=alloc<Real>(g.n);g.uz=alloc<Real>(g.n);g.excess=alloc<Real>(g.n);
            g.type=alloc<int>(g.n);g.proposal=alloc<int>(g.n);g.planned=alloc<int>(g.n);g.recipients=alloc<int>(g.n);error=alloc<int>(5);
            if(c.move_droplets){
                g.droplet_leader=alloc<int>(g.n);
                g.droplet_next=alloc<int>(g.n);
                g.droplet_x=alloc<Real>(g.n);CPU_CHECK(host_zero(g.droplet_x,0,g.n*sizeof(Real)));
                g.droplet_y=alloc<Real>(g.n);CPU_CHECK(host_zero(g.droplet_y,0,g.n*sizeof(Real)));
                g.droplet_z=alloc<Real>(g.n);CPU_CHECK(host_zero(g.droplet_z,0,g.n*sizeof(Real)));
            }
            cell_pass(threads,k_initialize,g.n,g,c);
        }catch(...){for(void* p:allocations)host_free(p);throw;}
    }
    Simulation(const Simulation&)=delete;Simulation& operator=(const Simulation&)=delete;
    ~Simulation(){for(void* p:allocations)host_free(p);}
    std::string checkpoint_signature() const {
        std::ostringstream out;
        out<<std::setprecision(17)<<c.nx<<','<<c.ny<<','<<c.nz<<','<<c.tau<<','<<c.gravity<<','
           <<c.fill_height<<','<<c.side_gap<<','<<c.ledge_length<<','<<c.ledge_drop<<','<<c.pillar_gap<<','
           <<c.dam<<','<<c.waterfall<<','<<c.pillar<<','<<c.slip_walls<<','<<c.reconstruct_wall_gas
           <<','<<c.trt<<','<<c.move_droplets;
        if(c.opposing_dams||c.slide||c.spiral)out<<','<<c.scene_name();
        if(c.collision_offset)out<<','<<c.collision_offset;
        if(c.emptying_priority)out<<",emptying-priority";
        return "surface-checkpoint-v1 " + out.str();
    }
    template<class T>
    void transfer_checkpoint(std::istream* input,std::ostream* output,T* data,std::size_t count){
        static_assert(std::is_trivially_copyable_v<T>);
        constexpr std::size_t chunk_size=1<<18;
        std::vector<T> chunk(std::min(count,chunk_size));
        for(std::size_t offset=0;offset<count;offset+=chunk_size){
            const std::size_t bytes=std::min(chunk_size,count-offset)*sizeof(T);
            if(input){
                input->read(reinterpret_cast<char*>(chunk.data()),bytes);
                CPU_CHECK(host_copy(data+offset,chunk.data(),bytes,HostCopy));
            }else{
                CPU_CHECK(host_copy(chunk.data(),data+offset,bytes,HostCopy));
                output->write(reinterpret_cast<const char*>(chunk.data()),bytes);
            }
        }
    }
    void checkpoint_arrays(std::istream* input,std::ostream* output){
        transfer_checkpoint(input,output,g.f,std::size_t(Q)*g.n);
        transfer_checkpoint(input,output,g.mass,g.n);
        transfer_checkpoint(input,output,g.type,g.n);
        if(c.move_droplets){
            transfer_checkpoint(input,output,g.droplet_x,g.n);
            transfer_checkpoint(input,output,g.droplet_y,g.n);
            transfer_checkpoint(input,output,g.droplet_z,g.n);
        }
    }
    void save_checkpoint(const std::filesystem::path& path,Real initial_mass){
        const auto staging=path.string()+".tmp";
        std::ofstream out;
        out.exceptions(std::ios::failbit|std::ios::badbit);
        out.open(staging,std::ios::binary);
        out<<checkpoint_signature()<<'\n'<<completed_steps<<' '<<std::setprecision(17)
           <<initial_mass<<' '<<spray_exception_steps<<' '<<spray_fill_repairs<<' '
           <<connected_fill_repairs<<' '<<wall_spray_streak<<' '<<wall_spray_steps<<'\n';
        checkpoint_arrays(nullptr,&out);
        out.close();
        std::filesystem::rename(staging,path);
    }
    Real restore_checkpoint(const std::filesystem::path& path){
        std::ifstream in;
        in.exceptions(std::ios::failbit|std::ios::badbit);
        in.open(path,std::ios::binary);
        std::string signature;
        std::getline(in,signature);
        if(signature!=checkpoint_signature())
            throw std::runtime_error("Checkpoint geometry or physics settings differ");
        Real initial_mass=0;
        std::string state_line;
        std::getline(in,state_line);
        std::istringstream state(state_line);
        if(!(state>>completed_steps>>initial_mass>>spray_exception_steps>>spray_fill_repairs>>connected_fill_repairs)
           ||completed_steps<0||completed_steps>c.steps||!std::isfinite(initial_mass)||initial_mass<=0
           ||spray_exception_steps<0||spray_fill_repairs<0||connected_fill_repairs<0)
            throw std::runtime_error("Invalid checkpoint state");
        state>>std::ws;
        if(!state.eof()&&(!(state>>wall_spray_streak>>wall_spray_steps)||wall_spray_streak<0||wall_spray_steps<0))
            throw std::runtime_error("Invalid wall spray checkpoint state");
        checkpoint_arrays(&in,nullptr);
        // Refresh derived macroscopic values used by validation after restart.
        cell_pass(threads,k_collide,g.n,g,c);
        return initial_mass;
    }
    bool repair_connected_deficit(int bad,const Fields& f){
        if(!c.repair_connected_fill||connected_fill_repairs>=32)return false;
        const Real deficit=-f.mass[bad];
        std::vector<std::pair<int,Real>> donors;
        Real available=0;
        for(int i=1;i<Q;++i){
            const int b=neighbor(bad,i,c);
            if(b<0||f.types[b]!=Interface||!(f.density[b]>0))continue;
            const Real capacity=f.mass[b]-.05*f.density[b];
            if(!(capacity>0))continue;
            donors.emplace_back(b,capacity);
            available+=capacity;
        }
        if(available<deficit)return false;
        // Zero the signed deficit without turning the cell into gas. This
        // keeps the interface layer intact where it borders liquid.
        for(const auto& [donor,capacity]:donors){
            const Real remaining=f.mass[donor]-deficit*(capacity/available);
            CPU_CHECK(host_copy(g.mass+donor,&remaining,sizeof(remaining),HostCopy));
        }
        const Real zero=0;
        CPU_CHECK(host_copy(g.mass+bad,&zero,sizeof(zero),HostCopy));
        ++connected_fill_repairs;
        std::cout<<"step="<<completed_steps<<" repaired connected fill deficit="<<deficit<<'\n';
        return true;
    }
    bool repair_one_spray_fill(bool from_mach=false){
        if((!c.repair_spray_fill||spray_fill_repairs>=32)
           &&(!c.repair_connected_fill||connected_fill_repairs>=32))return false;
        const Fields f=fields();
        const Real limit2=c.mach_limit*c.mach_limit;
        int bad=-1,trace=-1;
        Real trace_fill=1e-4;
        for(int x=0;x<g.n;++x){
            if(f.types[x]!=Interface||!(f.density[x]>0))continue;
            const Real raw=f.mass[x]/f.density[x];
            if(from_mach){
                const Real* u=f.velocity.data()+3*x;
                const Real mach2=3*(u[0]*u[0]+u[1]*u[1]+u[2]*u[2]);
                if(!(mach2>=limit2))continue;
                if(raw>0&&raw<=trace_fill){
                    // A trace with no wet or solid neighbors can be returned
                    // to the pool if its speed would otherwise stop the run.
                    bool isolated=true;
                    for(int i=1;i<Q&&isolated;++i){
                        const int b=neighbor(x,i,c);
                        isolated=b>=0&&f.types[b]==Gas;
                    }
                    if(isolated){trace=x;trace_fill=raw;}
                }
                if(!(raw<0&&raw>=-.25))continue;
            }else{
                if(raw>=-.25&&raw<=1.25)continue;
                if(!(raw>=-.30&&raw<-.25))return false;
            }
            if(bad>=0)return false;
            bad=x;
        }
        if(bad<0&&c.repair_spray_fill&&spray_fill_repairs<32)bad=trace;
        if(bad<0)return false;
        int members[wall_cluster_limit]{bad};
        int member_count=1,interfaces=0;
        for(int i=1;i<Q;++i){
            const int b=neighbor(bad,i,c);
            if(b<0||f.types[b]==Liquid||(f.types[b]==Solid&&!(from_mach&&wall(b,c))))
                return !from_mach&&repair_connected_deficit(bad,f);
            if(f.types[b]==Interface){
                if(++interfaces>(from_mach?wall_cluster_limit-1:2))
                    return !from_mach&&repair_connected_deficit(bad,f);
                if(from_mach)members[member_count++]=b;
            }
        }
        // Confirm detachment through the whole compact interface component.
        // Keep the same cell-count bound as the existing spray guard.
        for(int member=1;member<member_count;++member){
            for(int i=1;i<Q;++i){
                const int b=neighbor(members[member],i,c);
                if(b<0||f.types[b]==Liquid||(f.types[b]==Solid&&!wall(b,c)))return false;
                if(f.types[b]!=Interface||std::find(members,members+member_count,b)!=members+member_count)continue;
                if(member_count==wall_cluster_limit)return false;
                members[member_count++]=b;
            }
        }
        if(!c.repair_spray_fill||spray_fill_repairs>=32)return repair_connected_deficit(bad,f);
        // Transfer the signed mass to a nearby interface with room for it.
        // Search through gas or interface, never through solid.
        const Real mass=f.mass[bad];
        std::vector<int> queue{bad};
        std::vector<std::uint8_t> visited(g.n);
        visited[bad]=1;
        int donor=-1;
        const int search_limit=from_mach?32:6;
        for(int depth=0,begin=0;depth<search_limit&&donor<0;++depth){
            const int end=int(queue.size());
            for(int j=begin;j<end&&donor<0;++j)for(int i=1;i<Q;++i){
                const int b=neighbor(queue[j],i,c);
                if(b<0||f.types[b]==Solid||f.types[b]==Liquid
                   ||visited[b])continue;
                visited[b]=1;
                const Real updated=f.mass[b]+mass;
                if(f.types[b]==Interface&&f.density[b]>0&&updated>=.05*f.density[b]
                   &&(mass<0||updated<=f.density[b])){
                    donor=b;
                    break;
                }
                queue.push_back(b);
            }
            begin=end;
        }
        if(donor<0)return !from_mach&&repair_connected_deficit(bad,f);
        const Real remaining=f.mass[donor]+mass, zero=0;
        const int gas=Gas;
        CPU_CHECK(host_copy(g.mass+donor,&remaining,sizeof(remaining),HostCopy));
        CPU_CHECK(host_copy(g.mass+bad,&zero,sizeof(zero),HostCopy));
        CPU_CHECK(host_copy(g.type+bad,&gas,sizeof(gas),HostCopy));
        ++spray_fill_repairs;
        std::cout<<"step="<<completed_steps<<" transferred detached remnant mass="<<mass<<'\n';
        return true;
    }
    void check(bool allow_repair=true,bool count_step=true){
        CPU_CHECK(host_zero(error,0,5*sizeof(int)));serial_pass(validate,g.n,g,c,error);
        int validation[5]{};
        CPU_CHECK(host_copy(validation,error,sizeof(validation),HostCopy));
        int code=validation[0];
        if(code==4&&allow_repair&&(c.merge_wall_spray||c.spiral)&&c.repair_spray_fill&&repair_one_spray_fill(true)){
            check(false,count_step);
            return;
        }
        if(!code&&count_step){
            wall_spray_streak=(validation[2]||validation[3])?wall_spray_streak+1:0;
            if(wall_spray_streak>c.wall_spray_grace)code=4;
            else if(validation[2]||validation[3])++wall_spray_steps;
        }
        if(code==6&&allow_repair&&(c.repair_spray_fill||c.repair_connected_fill)&&repair_one_spray_fill()){
            check(false);
            return;
        }
        if(!code&&count_step&&validation[1])++spray_exception_steps;
        if(code){
            std::ostringstream message;
            message<<"CPU validation failed at step "<<completed_steps<<", code "<<code
                   <<" (1 mass, 2 population, 3 density, 4 Mach>="<<c.mach_limit<<", 5 topology, 6 fill overshoot)";
            if(code==4){
                message<<"; over-limit spray cells="<<validation[1]
                       <<"; wall spray cells="<<validation[2]<<"; trace film cells="<<validation[3]<<" streak="<<wall_spray_streak;
                auto f=fields();int peak=0,listed=0;Real maximum=-1;
                for(int x=0;x<g.n;++x)if(wet(int(f.types[x]))){
                    Real a=f.velocity[3*x],b=f.velocity[3*x+1],d=f.velocity[3*x+2];
                    Real speed2=a*a+b*b+d*d;
                    if(speed2>maximum){maximum=speed2;peak=x;}
                    if(3*speed2>=c.mach_limit*c.mach_limit&&listed<12){
                        message<<" [cell "<<x%c.nx<<','<<(x/c.nx)%c.ny<<','<<x/(c.nx*c.ny)
                               <<" type="<<f.types[x]<<" fill="<<f.mass[x]/f.density[x]
                               <<" Mach="<<std::sqrt(3*speed2)<<']';
                        ++listed;
                    }
                }
                int counts[4]={};
                for(int i=1;i<Q;++i){int b=neighbor(peak,i,c);++counts[b<0?Solid:int(f.types[b])];}
                message<<"; fastest wet cell xyz=("<<peak%c.nx<<','<<(peak/c.nx)%c.ny<<','<<peak/(c.nx*c.ny)
                       <<") type="<<f.types[peak]<<" raw_fill="<<f.mass[peak]/f.density[peak]
                       <<" velocity=("<<f.velocity[3*peak]<<','<<f.velocity[3*peak+1]<<','<<f.velocity[3*peak+2]
                       <<") Mach="<<std::sqrt(3*maximum)<<" neighbors gas/liquid/interface/solid="
                       <<counts[Gas]<<'/'<<counts[Liquid]<<'/'<<counts[Interface]<<'/'<<counts[Solid];
            }else if(code==6){
                auto f=fields();
                for(int x=0;x<g.n;++x)if(f.types[x]==Interface){
                    Real fill=f.mass[x]/f.density[x];
                    if(fill>=-.25&&fill<=1.25)continue;
                    Real transported_mass=0;
                    int proposed=0,planned=0,recipients=0;
                    CPU_CHECK(host_copy(&transported_mass,g.mass_next+x,sizeof(Real),HostCopy));
                    CPU_CHECK(host_copy(&proposed,g.proposal+x,sizeof(int),HostCopy));
                    CPU_CHECK(host_copy(&planned,g.planned+x,sizeof(int),HostCopy));
                    CPU_CHECK(host_copy(&recipients,g.recipients+x,sizeof(int),HostCopy));
                    message<<"; interface xyz=("<<x%c.nx<<','<<(x/c.nx)%c.ny<<','<<x/(c.nx*c.ny)
                           <<") raw_fill="<<fill<<" transported_fill="<<transported_mass/f.density[x]
                           <<" proposed="<<proposed<<" planned="<<planned<<" recipients="<<recipients;
                    break;
                }
            }
            throw std::runtime_error(message.str());
        }
    }
    void step(){
#define PASS(name) cell_pass(threads,k_##name,g.n,g,c)
        PASS(collide);PASS(transport);PASS(propose);PASS(topology);PASS(refill);PASS(excess);PASS(finalize);
#undef PASS
        std::swap(g.f,g.next);++completed_steps;
        // Preserve the serial order of droplet moves and validation counters.
        if(c.move_droplets&&completed_steps%droplet_interval==0){
            serial_pass(integrate_droplets,g.n,g,c);
            serial_pass(propose_droplets,g.n,g,c);
            serial_pass(claim_droplets,g.n,g,c);
            serial_pass(receive_droplets,g.n,g,c);
            serial_pass(commit_droplets,g.n,g);
        }
        check();
    }
    Fields fields(){
        std::vector<Real> pop(std::size_t(Q)*g.n),mass(g.n);std::vector<int> type(g.n);
        CPU_CHECK(host_copy(pop.data(),g.f,pop.size()*sizeof(Real),HostCopy));
        CPU_CHECK(host_copy(mass.data(),g.mass,g.n*sizeof(Real),HostCopy));
        CPU_CHECK(host_copy(type.data(),g.type,g.n*sizeof(int),HostCopy));
        Fields f;f.density.resize(g.n);f.velocity.resize(3*g.n);f.fraction.resize(g.n);f.mass=mass;f.types.resize(g.n);f.solid.resize(g.n);
        for(int x=0;x<g.n;++x){f.types[x]=type[x];f.solid[x]=type[x]==Solid?solid_type(x,c):0;if(!wet(type[x]))continue;
            Real r=0,ux=0,uy=0,uz=0;
            for(int i=0;i<Q;++i){Real v=pop[g.at(i,x)];r+=v;ux+=v*cx(i);uy+=v*cy(i);uz+=v*cz(i);}
            f.density[x]=r;f.velocity[3*x]=ux/r;f.velocity[3*x+1]=uy/r;f.velocity[3*x+2]=uz/r+.5*c.gravity;
            f.fraction[x]=type[x]==Liquid?1:bounded(mass[x]/r);
        }
        return f;
    }
};
struct Stats {Real mass=0,bulk_mass=0,bulk_kinetic_energy=0,speed=0,liquid_speed=0,interface_speed=0,min_fill=1,max_fill=0;int interfaces=0;};
Stats stats(const Fields& f){
    Stats s;
    for(std::size_t x=0;x<f.mass.size();++x){s.mass+=f.mass[x];
        Real a=f.velocity[3*x],b=f.velocity[3*x+1],c=f.velocity[3*x+2];s.speed=std::max(s.speed,std::sqrt(a*a+b*b+c*c));
        Real speed=std::sqrt(a*a+b*b+c*c);
        if(f.types[x]==Liquid){
            s.liquid_speed=std::max(s.liquid_speed,speed);
            s.bulk_mass+=f.mass[x];
            s.bulk_kinetic_energy+=.5*f.mass[x]*(a*a+b*b+c*c);
        }
        if(f.types[x]==Interface)s.interface_speed=std::max(s.interface_speed,speed);
        if(f.types[x]==Interface){++s.interfaces;Real e=f.mass[x]/f.density[x];s.min_fill=std::min(s.min_fill,e);s.max_fill=std::max(s.max_fill,e);}
    }return s;
}
void run(Config c,const std::filesystem::path& path,bool check_only=false,bool surface_only=false,
         int checkpoint_step=-1,const std::filesystem::path& resume={},Benchmark* benchmark=nullptr,
         int threads=1,bool threaded_mode=false){
    Simulation sim(c,threads);
    Real initial=resume.empty()?0:sim.restore_checkpoint(resume);
    sim.check(false,resume.empty());
    const Fields start=sim.fields();
    if(resume.empty())initial=stats(start).mass;
    const int first_step=sim.completed_steps;
    if(checkpoint_step>=0&&(checkpoint_step<first_step||checkpoint_step>c.steps))
        throw std::invalid_argument("Checkpoint step must be within the run");
    std::vector<std::pair<int,std::string>> frames;std::ofstream diagnostics;
    if(!check_only){
        if(std::filesystem::exists(path)&&!std::filesystem::is_empty(path))throw std::runtime_error("Output directory must be empty: "+path.string());
        std::filesystem::create_directories(path);diagnostics.exceptions(std::ios::badbit|std::ios::failbit);diagnostics.open(path/"diagnostics.csv");
        diagnostics<<"step,liquid_mass,relative_mass_error,max_speed,max_mach,interface_cells,min_raw_fraction,max_raw_fraction,max_liquid_speed,max_interface_speed,bulk_mass,bulk_kinetic_energy\n";
        std::ofstream meta;meta.exceptions(std::ios::badbit|std::ios::failbit);meta.open(path/"run.txt");meta<<std::setprecision(17)<<"backend="<<(threaded_mode?"threaded_cpu":"serial_cpu")<<"\nthreads="<<threads<<"\nscene="<<c.scene_name()<<"\nsize="<<c.nx<<","<<c.ny<<","<<c.nz<<"\nsteps="<<c.steps<<"\noutput_every="<<c.output_every<<"\ntau="<<c.tau<<"\ngravity_z="<<c.gravity<<"\natmospheric_density=1\nsurface_tension=0\n";
        meta<<"wall_boundary="<<(c.slip_walls?"free_slip":"no_slip")<<"\nfill_height="<<c.initial_height()<<"\nside_gap="<<c.side_gap<<'\n';
        if(c.waterfall)meta<<"ledge_height="<<c.ledge_height()<<"\nledge_length="<<c.ledge_end()<<"\nledge_drop="<<c.ledge_drop<<'\n';
        if(c.slide)meta<<"drain_x="<<c.drain_x()<<"\ndrain_radius="<<c.drain_radius()<<'\n';
        if(c.spiral)meta<<"spiral_turns=2\nfeed=gravity_reservoir\n";
        if(c.collision_offset)meta<<"collision_offset="<<c.collision_offset<<'\n';
        if(c.emptying_priority)meta<<"emptying_priority=1\n";
        if(c.pillar)meta<<"obstacle=square_pillar\nobstacle_boundary=no_slip\npillar_x="<<c.pillar_x()<<"\npillar_gap="<<c.pillar_gap<<"\nreservoir_end="<<c.reservoir_end()<<'\n';
        meta<<"collision="<<(c.trt?"TRT":"BGK")<<"\n";
        if(c.reconstruct_wall_gas){
            meta<<"wall_gas_link=atmospheric_reconstruction\n";
            if(c.move_droplets)meta<<"vertical_wall_droplet_advection=1\n";
        }
        if(c.merge_wall_spray)meta<<"compact_spray_transport=1\n";
        if(c.wall_spray_grace)meta<<"wall_spray_grace="<<c.wall_spray_grace<<'\n';
        if(!resume.empty())meta<<"resume_step="<<first_step<<'\n';
        meta<<"mach_limit="<<c.mach_limit<<'\n';
        if(c.allow_high_mach)meta<<"allow_high_mach=1\n";
        if(c.allow_spray_clusters)meta<<"spray_mach_limit=0.18\nmax_detached_spray_cluster_cells="<<detached_spray_cluster_limit<<'\n';
        else if(c.allow_one_spray_cell)meta<<"spray_mach_limit=0.18\nmax_over_limit_spray_cells=1\n";
        if(c.repair_connected_fill)meta<<"repair_connected_fill=1\n";
        if(c.repair_spray_fill)meta<<"repair_spray_fill=1\n";
        if(c.move_droplets)meta<<"droplet_advection=1\n";
        if(c.ledge_drop)meta<<"ramp_boundary=interpolated\n";
    }
    for(int step=first_step;step<=c.steps;++step){
        if(step>first_step){
            const auto start_step=benchmark?Benchmark::Clock::now():Benchmark::Clock::time_point{};
            sim.step();
            if(benchmark)benchmark->record(Benchmark::Event::Timestep,step,start_step);
        }
        if(step%c.output_every&&step!=c.steps&&step!=first_step&&step!=checkpoint_step)continue;
        const auto start_snapshot=benchmark?Benchmark::Clock::now():Benchmark::Clock::time_point{};
        Fields f=sim.fields();Stats s=stats(f);Real err=std::abs(s.mass-initial)/initial;
        if(!std::isfinite(s.mass)||err>1e-9)throw std::runtime_error("Liquid mass conservation failed at step "+std::to_string(step));
        if(step==checkpoint_step){
            sim.save_checkpoint(path/("checkpoint_"+std::to_string(step)+".bin"),initial);
            std::cout<<"Saved restart checkpoint at step "<<step<<'\n';
        }
        if(check_only&&!c.dam&&c.gravity==0&&s.speed>1e-11)throw std::runtime_error("Static surface acquired velocity");
        std::cout<<"step="<<step<<" mass="<<std::setprecision(15)<<s.mass<<" relative_error="<<err<<" max_speed="<<s.speed<<" interfaces="<<s.interfaces<<'\n';
        if(!check_only){
            std::ostringstream name;name<<"surface_"<<std::setw(6)<<std::setfill('0')<<step<<".vti";
            write_vti(path/name.str(),c,f,step,surface_only);frames.emplace_back(step,name.str());write_pvd(path/"flow.pvd",frames);
            diagnostics<<std::setprecision(17)<<step<<','<<s.mass<<','<<err<<','<<s.speed<<','<<s.speed*std::sqrt(3.)<<','<<s.interfaces<<','<<s.min_fill<<','<<s.max_fill<<','<<s.liquid_speed<<','<<s.interface_speed<<','<<s.bulk_mass<<','<<s.bulk_kinetic_energy<<'\n';diagnostics.flush();
            if(benchmark)benchmark->record(Benchmark::Event::Snapshot,step,start_snapshot);
        }
    }
    if(c.allow_spray_clusters||c.allow_one_spray_cell||c.repair_spray_fill||c.repair_connected_fill||c.wall_spray_grace){
        std::cout<<"Steps using a detached spray speed exception: "<<sim.spray_exception_steps<<'\n';
        if(!check_only){
            std::ofstream meta(path/"run.txt",std::ios::app);
            meta.exceptions(std::ios::failbit|std::ios::badbit);
            meta<<"spray_exception_steps="<<sim.spray_exception_steps<<'\n'
                <<"spray_fill_repairs="<<sim.spray_fill_repairs<<'\n'
                <<"connected_fill_repairs="<<sim.connected_fill_repairs<<'\n'
                <<"wall_spray_steps="<<sim.wall_spray_steps<<'\n';
        }
    }
    if(check_only&&c.dam){
        Fields end=sim.fields();int changed=0;
        for(std::size_t x=0;x<end.types.size();++x)changed+=end.types[x]!=start.types[x];
        if(!changed)throw std::runtime_error("No interface type changes in moving-surface check");
        if(c.waterfall){
            int layer=c.nx*c.ny;
            Real pooled=0;
            for(int x=layer;x<2*layer;++x)pooled+=end.mass[x];
            if(pooled<=0)throw std::runtime_error("Waterfall check did not reach the floor");
        }
    }
}
void seed_test_droplet(Simulation& sim,int cell,Real mass,Real fall_speed){
    const int type=Interface;
    CPU_CHECK(host_copy(sim.g.type+cell,&type,sizeof(type),HostCopy));
    CPU_CHECK(host_copy(sim.g.mass+cell,&mass,sizeof(mass),HostCopy));
    for(int i=0;i<Q;++i){
        const Real population=eq(i,1,0,0,fall_speed);
        CPU_CHECK(host_copy(sim.g.f+sim.g.at(i,cell),&population,sizeof(population),HostCopy));
    }
}

void check_detached_droplet(bool pair,Real mass=.8,bool wall_merge=false){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;c.tau=.8;c.move_droplets=true;
    c.slip_walls=wall_merge;c.reconstruct_wall_gas=wall_merge;c.merge_wall_spray=wall_merge;
    Simulation sim(c);
    const int layer=c.nx*c.ny, origin=6+6*c.nx+8*layer;
    const Real fall_speed=-.025;
    seed_test_droplet(sim,origin,mass,fall_speed);
    if(pair)seed_test_droplet(sim,origin+1,mass,fall_speed);
    for(int step=0;step<48;++step)sim.step();
    const Fields end=sim.fields();
    for(int offset=0;offset<(pair?2:1);++offset){
        const int source=origin+offset,destination=source-layer;
        if(end.types[source]!=Gas||end.mass[source]!=0||end.types[destination]!=Interface
           ||std::abs(end.mass[destination]-mass)>1e-12
           ||std::abs(end.velocity[3*destination+2]-fall_speed)>1e-12)
            throw std::runtime_error("Detached droplet did not move with its mass and momentum");
    }
}

void check_spray_guard(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;c.allow_one_spray_cell=true;
    Simulation sim(c);
    const int layer=c.nx*c.ny;
    seed_test_droplet(sim,6+6*c.nx+8*layer,.8,-.065);
    sim.check();
    if(sim.spray_exception_steps!=1)throw std::runtime_error("Single spray cell was not counted");
    seed_test_droplet(sim,3+3*c.nx+8*layer,.8,-.065);
    try {
        sim.check();
    } catch(const std::runtime_error& error) {
        if(std::string(error.what()).find("over-limit spray cells=2")!=std::string::npos)return;
        throw;
    }
    throw std::runtime_error("Multiple over-limit spray cells did not trip the guard");
}

void check_spray_cluster_guard(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;c.allow_spray_clusters=true;
    Simulation sim(c);
    const int start=4+6*c.nx+8*c.nx*c.ny;
    for(int i=0;i<detached_spray_cluster_limit;++i)
        seed_test_droplet(sim,start+i,.05,i%2?-.03:-.065);
    seed_test_droplet(sim,start-2,.0004,-.065);
    sim.check();
    if(sim.spray_exception_steps!=1)throw std::runtime_error("Detached spray clusters were not counted");
    auto expect_mach_failure=[&](){
        try{sim.check();}
        catch(const std::runtime_error& error){
            if(std::string(error.what()).find("code 4 (")!=std::string::npos)return;
            throw;
        }
        throw std::runtime_error("Invalid spray cluster did not trip the Mach guard");
    };
    seed_test_droplet(sim,start-2,.0004,-.11);
    expect_mach_failure();
    seed_test_droplet(sim,start-2,.0004,-.065);
    seed_test_droplet(sim,start+detached_spray_cluster_limit,.05,-.03);
    expect_mach_failure();
}

void check_spray_fill_repair(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;c.repair_spray_fill=true;
    Simulation sim(c);
    const int bad=6+6*c.nx+8*c.nx*c.ny, donor=bad+1;
    seed_test_droplet(sim,bad,-.26,0);
    seed_test_droplet(sim,donor,.8,0);
    sim.check();
    const Fields after=sim.fields();
    if(sim.spray_fill_repairs!=1||after.types[bad]!=Gas||after.mass[bad]!=0
       ||after.types[donor]!=Interface||std::abs(after.mass[donor]-(.8-.26))>1e-12)
        throw std::runtime_error("Detached interface repair did not conserve mass");
}

void check_wall_gas_reconstruction(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;c.tau=.8;
    c.slip_walls=true;c.reconstruct_wall_gas=true;c.move_droplets=true;
    Simulation sim(c);
    const int film=6+c.nx+8*c.nx*c.ny;
    const Real mass=.4, tangent_speed=-.02;
    seed_test_droplet(sim,film,mass,tangent_speed);
    sim.step();
    const Fields after=sim.fields();
    if(std::abs(after.mass[film]-mass)>1e-12
       ||std::abs(after.velocity[3*film+2]-tangent_speed)>1e-12
       ||std::abs(after.velocity[3*film+1])>1e-12)
        throw std::runtime_error("Wall contact did not preserve tangential speed");
    for(int step=1;step<56;++step)sim.step();
    const Fields moved=sim.fields();
    if(moved.types[film]!=Gas||std::abs(moved.mass[film-c.nx*c.ny]-mass)>1e-12)
        throw std::runtime_error("Detached film did not move along the wall");
}

void check_mach_limit(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;c.mach_limit=.105;
    Simulation sim(c);
    seed_test_droplet(sim,6+6*c.nx+8*c.nx*c.ny,.8,-.103/std::sqrt(3.));
    sim.check();
    sim.c.mach_limit=.1;
    try {
        sim.check();
    } catch(const std::runtime_error& error) {
        if(std::string(error.what()).find("code 4")!=std::string::npos)return;
        throw;
    }
    throw std::runtime_error("Default Mach limit did not reject Mach 0.103");
}

void check_connected_fill_repair(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;c.repair_connected_fill=true;
    Simulation sim(c);
    const int bad=6+6*c.nx+8*c.nx*c.ny;
    seed_test_droplet(sim,bad,-.26,0);
    seed_test_droplet(sim,bad-1,.2,0);
    seed_test_droplet(sim,bad+1,.2,0);
    sim.check();
    const Fields after=sim.fields();
    if(sim.connected_fill_repairs!=1||after.types[bad]!=Interface||after.mass[bad]!=0
       ||std::abs(after.mass[bad-1]-.07)>1e-12||std::abs(after.mass[bad+1]-.07)>1e-12)
        throw std::runtime_error("Connected fill repair did not share the deficit");
}

void check_mach_spray_component_repair(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;
    c.repair_spray_fill=true;c.slip_walls=true;c.reconstruct_wall_gas=true;
    c.move_droplets=true;c.merge_wall_spray=true;
    Simulation sim(c);
    const int bad=4+6*c.nx+8*c.nx*c.ny, partner=bad+1;
    seed_test_droplet(sim,bad,-.08,-.103/std::sqrt(3.));
    seed_test_droplet(sim,partner,.5,0);
    seed_test_droplet(sim,bad+2,-.07,0);
    seed_test_droplet(sim,bad+3,.0001,0);
    const int outside=bad+4;
    seed_test_droplet(sim,outside,.5,0);
    if(sim.repair_one_spray_fill(true))
        throw std::runtime_error("Mach repair accepted a larger interface component");
    const int gas=Gas;
    const Real zero=0;
    CPU_CHECK(host_copy(sim.g.type+outside,&gas,sizeof(gas),HostCopy));
    CPU_CHECK(host_copy(sim.g.mass+outside,&zero,sizeof(zero),HostCopy));
    sim.check();
    const Fields after=sim.fields();
    if(sim.spray_fill_repairs!=1||after.types[bad]!=Gas||after.mass[bad]!=0
       ||after.types[partner]!=Interface||std::abs(after.mass[partner]-.42)>1e-12)
        throw std::runtime_error("Mach repair of a detached component did not conserve mass");

    seed_test_droplet(sim,bad-1,.00005,-.103/std::sqrt(3.));
    sim.check();
    const Fields after_trace=sim.fields();
    if(sim.spray_fill_repairs!=2||after_trace.types[bad-1]!=Gas||after_trace.mass[bad-1]!=0
       ||std::abs(after_trace.mass[partner]-.42005)>1e-12)
        throw std::runtime_error("Mach repair of a detached trace did not conserve mass");

}

void check_wall_spray_grace(){
    Config c;
    c.nx=c.ny=c.nz=12;c.fill_height=2;c.dam=false;c.gravity=0;
    c.slip_walls=true;c.reconstruct_wall_gas=true;c.wall_spray_grace=2;
    Simulation sim(c);
    seed_test_droplet(sim,6+c.nx+8*c.nx*c.ny,.8,-.105/std::sqrt(3.));
    sim.step();sim.step();
    if(sim.wall_spray_steps!=2)throw std::runtime_error("Wall spray allowance was not counted");
    try {
        sim.step();
    } catch(const std::runtime_error& error) {
        if(std::string(error.what()).find("streak=3")!=std::string::npos)return;
        throw;
    }
    throw std::runtime_error("Persistent wall spray did not trip the guard");
}

int main(int argc,char** argv){try{
    const auto solver_start=Benchmark::Clock::now();
    std::cout.setf(std::ios::unitbuf);
    Config c;
    // Match src_surface/Makefile demo-slosh: same initial state and physics.
    c.nx=64;c.ny=32;c.nz=32;c.fill_height=24;c.side_gap=2;
    c.slip_walls=c.reconstruct_wall_gas=c.move_droplets=true;
    c.allow_one_spray_cell=c.repair_spray_fill=c.repair_connected_fill=c.merge_wall_spray=true;
    c.wall_spray_grace=512;c.tau=.534369317712;c.gravity=-2e-5;
    c.steps=16000;c.output_every=80;
    // Select the original 32-cubed baseline before applying ordinary CLI overrides.
    for(int a=1;a<argc;++a)if(std::string(argv[a])=="--baseline")c=Config{};
    std::string path="../results/dam_break_cpu";bool test=false,info=false,gravity_given=false,surface_only=false;int scene_flags=0;
    int checkpoint_step=-1,threads=1;
    bool threaded_mode=false;
    std::filesystem::path resume,benchmark_dir;
    int tank_length=0;bool length_given=false;
    int tank_height=0;bool height_given=false;
    for(int a=1;a<argc;++a){std::string arg=argv[a];auto value=[&](){if(++a>=argc)throw std::invalid_argument("Missing value for "+arg);return std::string(argv[a]);};
        auto integer=[&](){auto v=value();std::size_t pos;int n=std::stoi(v,&pos);if(pos!=v.size())throw std::invalid_argument("Invalid integer");return n;};
        auto real=[&](){auto v=value();std::size_t pos;Real n=std::stod(v,&pos);if(pos!=v.size())throw std::invalid_argument("Invalid real");return n;};
        if(arg=="--baseline"){}else if(arg=="--tank"){c.dam=false;++scene_flags;}else if(arg=="--dam"){c.dam=true;++scene_flags;}
        else if(arg=="--waterfall"){c.waterfall=true;++scene_flags;}
        else if(arg=="--collision"){c.opposing_dams=true;++scene_flags;}
        else if(arg=="--collision-offset")c.collision_offset=integer();
        else if(arg=="--slide"){c.waterfall=true;c.slide=true;++scene_flags;}
        else if(arg=="--spiral"){c.spiral=true;++scene_flags;}
        else if(arg=="--size")c.nx=c.ny=c.nz=integer();
        else if(arg=="--length"){tank_length=integer();length_given=true;}
        else if(arg=="--height"){tank_height=integer();height_given=true;}
        else if(arg=="--fill-height"){c.fill_height=integer();if(c.fill_height<1)throw std::invalid_argument("Fill height must be at least 1");}
        else if(arg=="--side-gap")c.side_gap=integer();
        else if(arg=="--ledge-length"){c.ledge_length=integer();if(c.ledge_length<1)throw std::invalid_argument("Ledge length must be at least 1");}
        else if(arg=="--ledge-drop")c.ledge_drop=integer();
        else if(arg=="--pillar-gap")c.pillar_gap=integer();
        else if(arg=="--checkpoint-step"){checkpoint_step=integer();if(checkpoint_step<0)throw std::invalid_argument("Checkpoint step must be nonnegative");}
        else if(arg=="--resume")resume=value();
        else if(arg=="--benchmark-dir"){
            benchmark_dir=value();
            if(benchmark_dir.empty())throw std::invalid_argument("Benchmark directory must not be empty");
        }
        else if(arg=="--surface-only")surface_only=true;
        else if(arg=="--repair-connected-fill")c.repair_connected_fill=true;
        else if(arg=="--repair-spray-fill")c.repair_spray_fill=true;
        else if(arg=="--merge-wall-spray")c.merge_wall_spray=true;
        else if(arg=="--wall-spray-grace")c.wall_spray_grace=integer();
        else if(arg=="--mach-limit")c.mach_limit=real();
        else if(arg=="--allow-high-mach")c.allow_high_mach=true;
        else if(arg=="--allow-one-spray-cell")c.allow_one_spray_cell=true;
        else if(arg=="--allow-spray-clusters")c.allow_spray_clusters=true;
        else if(arg=="--move-droplets")c.move_droplets=true;
        else if(arg=="--trt")c.trt=true;
        else if(arg=="--emptying-priority")c.emptying_priority=true;
        else if(arg=="--pillar")c.pillar=true;
        else if(arg=="--reconstruct-wall-gas")c.reconstruct_wall_gas=true;
        else if(arg=="--slip-walls")c.slip_walls=true;
        else if(arg=="--threads"){
            threads=integer();
            if(threads<1)throw std::invalid_argument("Thread count must be positive");
            threaded_mode=true;
        }
        else if(arg=="--steps")c.steps=integer();else if(arg=="--output-every")c.output_every=integer();
        else if(arg=="--gravity"){c.gravity=real();gravity_given=true;}else if(arg=="--tau")c.tau=real();else if(arg=="--output")path=value();
        else if(arg=="--check")test=true;else if(arg=="--device-info")info=true;
        else if(arg=="--help"){std::cout<<"surface_cpu [--baseline] [--threads N] [--tank|--dam|--waterfall|--collision|--slide|--spiral] [--size N] [--collision-offset N] [--length NX] [--height NZ] [--fill-height N] [--ledge-length N] [--ledge-drop N] [--side-gap N] [--slip-walls] [--reconstruct-wall-gas] [--pillar] [--pillar-gap N] [--steps N] [--output-every N] [--gravity negative_gz] [--tau T] [--mach-limit M] [--allow-high-mach] [--wall-spray-grace STEPS] [--merge-wall-spray] [--trt] [--emptying-priority] [--output DIR] [--benchmark-dir PATH] [--surface-only] [--checkpoint-step STEP] [--resume FILE] [--move-droplets] [--allow-one-spray-cell|--allow-spray-clusters] [--repair-spray-fill] [--repair-connected-fill]\n--length and --height override x and z. Waterfall starts on a ledge halfway up the tank. Use --ledge-length to extend the ledge and --ledge-drop to slope the dry extension. --collision releases two mirrored dams. --slide extends the ramp to a drain over a closed basin. --spiral uses a two-turn flume with a top reservoir and side spillway. --side-gap adds dry cells along both sides of the initial dam. --baseline selects original 32-cubed settings before other overrides. CPU defaults: 64x32x32 dam/slosh, tau=.534369317712, gravity=-2e-5, 16000 steps, output every 80. --tank defaults to no gravity. --check runs serial versions of the regression suite. --device-info\n";return 0;}
        else throw std::invalid_argument("Unknown option: "+arg);
    }
    if(scene_flags>1)throw std::invalid_argument("Choose only one scene flag");
    if(length_given)c.nx=tank_length;
    if(height_given)c.nz=tank_height;
    if(!c.dam&&!gravity_given)c.gravity=0;
    if(!benchmark_dir.empty()&&(test||info||surface_only||checkpoint_step>=0||!resume.empty()||!Benchmark::is_slosh(c)))
        throw std::invalid_argument("Benchmark logging requires a fresh, full-field 64x32x32 slosh run");
    c.validate();
    if(threaded_mode){
#ifdef _OPENMP
        if(test)throw std::invalid_argument("--check uses the serial regression suite");
        if(threads>omp_get_thread_limit())throw std::invalid_argument("Thread count exceeds the OpenMP thread limit");
        omp_set_dynamic(0);
        int actual_threads=1;
        #pragma omp parallel num_threads(threads)
        {
            #pragma omp single
            actual_threads=omp_get_num_threads();
        }
        if(actual_threads!=threads)throw std::runtime_error("OpenMP did not supply the requested thread count");
#else
        throw std::invalid_argument("--threads requires the OpenMP build (make threaded)");
#endif
    }
    std::cout<<"Backend: "<<(threaded_mode?"OpenMP CPU":"serial CPU")
             <<" ("<<threads<<" threads, double precision)\n";
    if(info)return 0;
    if(test){check_detached_droplet(false);check_detached_droplet(true);check_detached_droplet(false,.067,true);check_spray_guard();check_spray_cluster_guard();check_spray_fill_repair();check_wall_gas_reconstruction();check_mach_limit();check_connected_fill_repair();check_mach_spray_component_repair();check_wall_spray_grace();Config t;t.nx=t.ny=t.nz=12;t.dam=false;t.gravity=0;t.steps=100;t.output_every=10;run(t,"",true);
        t.trt=true;run(t,"",true);
        t.dam=true;t.gravity=-1e-4;t.steps=1000;run(t,"",true);
        t.trt=false;run(t,"",true);
        // Regression for the former low-fill remnant Mach failure near 2100.
        t.nx=t.ny=t.nz=32;t.tau=.8;t.gravity=-5e-5;t.steps=5000;t.output_every=500;
        run(t,"",true);
        // Adjacent fill and empty proposals used to stall at step 1006.
        t.nx=t.ny=t.nz=48;t.gravity=-1.5e-4;t.steps=3500;
        run(t,"",true);
        // Exercise wet-to-wet and wet-to-gas reflected links in a shallow tank.
        t.nx=t.ny=64;t.nz=32;t.fill_height=24;t.slip_walls=true;
        t.tau=.56;t.gravity=-3.5e-5;t.steps=3500;
        run(t,"",true);
        t.nz=64;t.fill_height=24;t.side_gap=3;t.waterfall=true;t.ledge_length=34;
        t.tau=.58;t.gravity=-2.3e-5;t.steps=4000;
        run(t,"",true);
        t.ledge_drop=2;t.gravity=-1.4e-5;t.steps=5000;
        run(t,"",true);std::cout<<"CPU surface checks: PASS\n";
    }else{
        Benchmark benchmark;
        run(c,path,false,surface_only,checkpoint_step,resume,benchmark_dir.empty()?nullptr:&benchmark,threads,threaded_mode);
        if(!benchmark_dir.empty())benchmark.write(benchmark_dir,threaded_mode?"cpu_threaded":"cpu",c,Benchmark::elapsed_ns(solver_start),threads);
    }
    return 0;
}catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<'\n';return 1;}}
