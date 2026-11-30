#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _OPENMP
#include <omp.h>
#endif

namespace lbm {
constexpr int Q = 27;
constexpr double pi = 3.14159265358979323846;
struct Direction { int x, y, z; double w; };
inline const auto directions = [] {
    std::array<Direction, Q> d{};
    int q = 0;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                d[q++] = {x, y, z, (x ? 1./6 : 2./3) * (y ? 1./6 : 2./3) * (z ? 1./6 : 2./3)};
    return d;
}();
inline int wrap(int x, int n) { return x < 0 ? n-1 : (x >= n ? 0 : x); }
struct Macro { double rho = 0, ux = 0, uy = 0, uz = 0; };
inline double equilibrium(int q, const Macro& m) {
    const auto& d = directions[q];
    const double cu = d.x*m.ux + d.y*m.uy + d.z*m.uz;
    return d.w*m.rho*(1 + 3*cu + 4.5*cu*cu - 1.5*(m.ux*m.ux + m.uy*m.uy + m.uz*m.uz));
}
struct Diagnostics {
    long double mass = 0, px = 0, py = 0, pz = 0, energy = 0;
    double rho_min = std::numeric_limits<double>::infinity(), rho_max = 0, max_speed = 0;
    double min_population = std::numeric_limits<double>::infinity();
};
class Solver {
public:
    int nx, ny, nz, threads;
    std::size_t cells;
    double tau;
    std::vector<double> f, next;
    Solver(int x, int y, int z, double relaxation = .8, int nt = 1)
        : nx(x), ny(y), nz(z), threads(nt), cells(0), tau(relaxation) {
        if (x < 1 || y < 1 || z < 1 || nt < 1 || !std::isfinite(tau) || tau <= .5)
            throw std::invalid_argument("Positive dimensions/threads and finite tau > 0.5 required");
#ifndef _OPENMP
        if (nt != 1) throw std::invalid_argument("Serial build requires threads=1");
#endif
        const auto limit = std::numeric_limits<std::size_t>::max() / (2*Q*sizeof(double));
        cells = static_cast<std::size_t>(x);
        if (cells > limit/static_cast<unsigned>(y)) throw std::overflow_error("Grid too large");
        cells *= y;
        if (cells > limit/static_cast<unsigned>(z)) throw std::overflow_error("Grid too large");
        cells *= z;
        f.resize(Q*cells); next.resize(Q*cells);
    }
    std::size_t index(int x, int y, int z) const {
        return x + static_cast<std::size_t>(nx)*(y + static_cast<std::size_t>(ny)*z);
    }
    Macro macro(std::size_t c) const {
        Macro m;
        for (int q = 0; q < Q; ++q) {
            double v = f[q*cells+c];
            m.rho += v; m.ux += v*directions[q].x;
            m.uy += v*directions[q].y; m.uz += v*directions[q].z;
        }
        m.ux /= m.rho; m.uy /= m.rho; m.uz /= m.rho;
        return m;
    }
    void initialize(const std::string& kind, double amplitude = .05) {
        if (kind != "vortex" && kind != "shear" && kind != "rest" && kind != "uniform" && kind != "pulse")
            throw std::invalid_argument("Unknown initial condition");
        for (int z = 0; z < nz; ++z) for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x) {
            double X=2*pi*x/nx, Y=2*pi*y/ny, Z=2*pi*z/nz;
            Macro m{1,0,0,0};
            if (kind == "vortex") {
                m.ux = amplitude*std::sin(X)*std::cos(Y)*std::cos(Z);
                m.uy = -amplitude*std::cos(X)*std::sin(Y)*std::cos(Z);
                // Taylor-Green pressure with p=rho/3.
                m.rho += 3*amplitude*amplitude/16*(std::cos(2*X)+std::cos(2*Y))*(std::cos(2*Z)+2);
            } else if (kind == "shear") m.ux = amplitude*std::sin(Y);
            else if (kind == "uniform") { m.ux=.02; m.uy=-.01; m.uz=.015; }
            else if (kind == "pulse") {
                double dx=(x-.5*(nx-1))/nx, dy=(y-.5*(ny-1))/ny, dz=(z-.5*(nz-1))/nz;
                m.rho += .01*std::exp(-100*(dx*dx+dy*dy+dz*dz));
            }
            auto c=index(x,y,z);
            for (int q=0;q<Q;++q) f[q*cells+c]=equilibrium(q,m);
        }
    }
    // Fused BGK collision and PUSH streaming. For each direction the periodic
    // destination mapping is bijective: every output has exactly one writer.
    // Both buffers contain pre-collision populations at integer timesteps.
    void step(bool collide = true) {
        const double omega = collide ? 1/tau : 0;
        int invalid = 0;
#ifdef _OPENMP
#pragma omp parallel for schedule(static) num_threads(threads) reduction(|:invalid) if(threads > 1)
#endif
        for (int z=0;z<nz;++z) {
            for (int y=0;y<ny;++y) for (int x=0;x<nx;++x) {
                const auto c=index(x,y,z);
                const Macro m=macro(c);
                if (!std::isfinite(m.rho) || m.rho <= 0 || !std::isfinite(m.ux) || !std::isfinite(m.uy) || !std::isfinite(m.uz)) {
                    invalid=1; continue;
                }
                for (int q=0;q<Q;++q) {
                    const auto& d=directions[q];
                    auto dst=index(wrap(x+d.x,nx),wrap(y+d.y,ny),wrap(z+d.z,nz));
                    double old=f[q*cells+c];
                    double value=collide ? old + omega*(equilibrium(q,m)-old) : old;
                    if (!std::isfinite(value)) invalid=1;
                    next[q*cells+dst]=value;
                }
            }
        }
        if (invalid) throw std::runtime_error("Nonfinite or nonpositive-density state during update");
        f.swap(next);
    }
    Diagnostics diagnostics() const {
        Diagnostics d;
        for (double v:f) {
            if (!std::isfinite(v)) throw std::runtime_error("Nonfinite population");
            d.min_population=std::min(d.min_population,v);
        }
        for (std::size_t c=0;c<cells;++c) {
            auto m=macro(c);
            double u2=m.ux*m.ux+m.uy*m.uy+m.uz*m.uz;
            if (!(m.rho>0) || !std::isfinite(u2)) throw std::runtime_error("Invalid macroscopic state");
            d.mass+=m.rho; d.px+=m.rho*m.ux; d.py+=m.rho*m.uy; d.pz+=m.rho*m.uz;
            d.energy+=.5*m.rho*u2;
            d.rho_min=std::min(d.rho_min,m.rho); d.rho_max=std::max(d.rho_max,m.rho);
            d.max_speed=std::max(d.max_speed,std::sqrt(u2));
        }
        d.energy/=cells;
        return d;
    }
};
inline void check_conservation(const Diagnostics& a,const Diagnostics& b,std::size_t cells) {
    if (std::abs((b.mass-a.mass)/a.mass)>1e-10L ||
        std::max({std::abs(b.px-a.px),std::abs(b.py-a.py),std::abs(b.pz-a.pz)})/cells>1e-11L)
        throw std::runtime_error("Mass or momentum conservation check failed");
}
} // namespace lbm
