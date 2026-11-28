// Extended regression for the uploaded run that failed near step 2100.
#define main existing_host_checks_main
#include "host_checks.cpp"
#undef main
#include <cstdlib>
int main(int argc,char** argv){try{
    Config c;c.tau=argc>1?std::atof(argv[1]):.8;
    c.gravity=argc>2?std::atof(argv[2]):-5e-5;
    int steps=argc>3?std::atoi(argv[3]):5000;
    Host h(c);Real initial=h.mass();
    for(int step=1;step<=steps;++step){
        h.step();
        try{h.validate();}catch(const std::exception& e){
            int peak=0;Real maximum=0;
            for(int x=0;x<h.g.n;++x)if(wet(h.g.type[x])){
                moments(x,h.g,c,h.g.f);
                if(h.g.type[x]==Interface&&(h.g.mass[x]/h.g.rho[x]<-.25||h.g.mass[x]/h.g.rho[x]>1.25))
                    std::cerr<<"bad fill xyz="<<x%c.nx<<','<<(x/c.nx)%c.ny<<','<<x/(c.nx*c.ny)<<" value="<<h.g.mass[x]/h.g.rho[x]<<'\n';
                Real u=h.g.ux[x],v=h.g.uy[x],w=h.g.uz[x],s=u*u+v*v+w*w;
                if(s>maximum){maximum=s;peak=x;}
            }
            int counts[4]={};for(int i=1;i<Q;++i){int b=neighbor(peak,i,c);++counts[b<0?Solid:h.g.type[b]];}
            std::cerr<<"peak="<<peak%c.nx<<','<<(peak/c.nx)%c.ny<<','<<peak/(c.nx*c.ny)
                     <<" fill="<<h.g.mass[peak]/h.g.rho[peak]<<" types="<<counts[0]<<','<<counts[1]<<','<<counts[2]<<','<<counts[3]<<'\n';
            std::cerr<<"step="<<step<<" "<<e.what()<<'\n';throw;
        }
        if(step%500==0||step==steps){
            Real max_speed=0;int front=0;
            for(int x=0;x<h.g.n;++x)if(wet(h.g.type[x])){
                Real u=h.g.ux[x],v=h.g.uy[x],w=h.g.uz[x];
                max_speed=std::max(max_speed,std::sqrt(u*u+v*v+w*w));
                if(h.g.mass[x]/h.g.rho[x]>=.5)front=std::max(front,x%c.nx);
            }
            Real error=std::abs(h.mass()-initial)/initial;
            require(error<1e-9,"mass regression");
            std::cout<<"step="<<step<<" front="<<front<<" max_speed="<<max_speed<<" mass_error="<<error<<std::endl;
        }
    }
    if(c.tau==.8&&c.gravity==-5e-5&&steps==5000){
        int front=0;
        for(int x=0;x<h.g.n;++x)if(wet(h.g.type[x])&&h.g.mass[x]/h.g.rho[x]>=.5)front=std::max(front,x%c.nx);
        require(front>=24,"dam did not spread far enough");
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
