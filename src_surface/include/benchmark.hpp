#pragma once
#include "config.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <vector>

namespace fs_lbm {
class Benchmark {
public:
    using Clock = std::chrono::steady_clock;
    enum class Event { Timestep, Snapshot };

    static std::int64_t elapsed_ns(Clock::time_point start) {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
    }

    void record(Event event, int step, Clock::time_point start) {
        samples.push_back({event,step,elapsed_ns(start)});
    }

    static bool is_slosh(const Config& c) {
        return c.dam && !c.waterfall && !c.opposing_dams && !c.spiral && !c.pillar
            && c.nx==64 && c.ny==32 && c.nz==32 && c.fill_height==24 && c.side_gap==2;
    }

    void write(const std::filesystem::path& root, const char* backend,
               const Config& c, std::int64_t total_ns, int cpu_threads=0) const {
        const auto directory=root/backend;
        std::filesystem::create_directories(directory);
        const auto staging=directory/".writing";
        if(!std::filesystem::create_directory(staging))
            throw std::runtime_error("Benchmark staging directory already exists: "+staging.string());
        try {
            std::vector<std::int64_t> timestep, snapshot;
            std::ofstream raw;
            raw.exceptions(std::ios::badbit|std::ios::failbit);
            raw.open(staging/"timings.csv");
            raw<<"event,step,elapsed_ns\n";
            for(const auto& sample:samples){
                const bool is_step=sample.event==Event::Timestep;
                (is_step?timestep:snapshot).push_back(sample.ns);
                raw<<(is_step?"timestep":"snapshot")<<','<<sample.step<<','<<sample.ns<<'\n';
            }
            raw.close();

            std::ofstream summary;
            summary.exceptions(std::ios::badbit|std::ios::failbit);
            summary.open(staging/"summary.csv");
            summary<<"backend,nx,ny,nz,lattice_sites,requested_steps,completed_steps,output_every,snapshots,total_solver_ns,"
                   <<"timestep_total_ns,timestep_mean_ns,timestep_median_ns,timestep_p95_ns,"
                   <<"snapshot_total_ns,snapshot_mean_ns,snapshot_median_ns,snapshot_p95_ns,"
                   <<"timestep_ns_per_site,end_to_end_ns_per_timestep,end_to_end_ns_per_snapshot,end_to_end_ns_per_site_per_timestep,cpu_threads\n";
            summary<<std::setprecision(17)<<backend<<','<<c.nx<<','<<c.ny<<','<<c.nz<<','<<c.cells()<<','
                   <<c.steps<<','<<timestep.size()<<','<<c.output_every<<','<<snapshot.size()<<','<<total_ns;
            const auto step_ns=write_stats(summary,timestep);
            write_stats(summary,snapshot);
            const auto site_steps=static_cast<std::uint64_t>(c.cells())*timestep.size();
            write_ratio(summary,step_ns,site_steps);
            write_ratio(summary,total_ns,timestep.size());
            write_ratio(summary,total_ns,snapshot.size());
            write_ratio(summary,total_ns,site_steps);
            summary<<',';
            if(cpu_threads)summary<<cpu_threads;
            summary<<'\n';
            summary.close();

            std::filesystem::rename(staging/"timings.csv",directory/"timings.csv");
            std::filesystem::rename(staging/"summary.csv",directory/"summary.csv");
            std::filesystem::remove(staging);
        } catch(...) {
            std::error_code ignored;
            std::filesystem::remove_all(staging,ignored);
            throw;
        }
    }

private:
    struct Sample { Event event; int step; std::int64_t ns; };
    std::vector<Sample> samples;

    static void write_ratio(std::ostream& out, std::int64_t numerator, std::uint64_t denominator) {
        out<<',';
        if(denominator)out<<static_cast<double>(numerator)/denominator;
    }

    static std::int64_t write_stats(std::ostream& out, std::vector<std::int64_t>& times) {
        std::int64_t total=0;
        for(const auto ns:times)total+=ns;
        out<<','<<total;
        write_ratio(out,total,times.size());
        if(times.empty()){
            out<<",,";
        }else{
            std::sort(times.begin(),times.end());
            const auto n=times.size();
            const double median=(static_cast<double>(times[(n-1)/2])+times[n/2])/2;
            const auto p95_rank=n-n/20;
            out<<','<<median<<','<<times[p95_rank-1];
        }
        return total;
    }
};
}
