# CPU baseline: 3D lattice Boltzmann fluid simulation

Standalone **CPU-only C++17 D3Q27 BGK solver**, with double precision, periodic
boundaries, single-thread and OpenMP execution, correctness tests, benchmarks,
and a 3D Taylor–Green vortex demonstration. No CUDA, GPU libraries, or GPU compute
are used. Existing project files are untouched.

This is a single-phase fluid velocity/density simulation, not a water-surface
renderer. The demo visualizes a decaying vortex field. VTK files contain the full
3D fields; the GIF shows three orthogonal slices through that volume.

## Build and run on this Windows machine

Run from the repository root with MSYS2 UCRT64 `g++` on PATH:

```powershell
./cpu_baseline/scripts/build.ps1
./cpu_baseline/build/lbm.exe test
./cpu_baseline/build/lbm.exe bench --n 64 --steps 100 --threads 1 --repeats 5
./cpu_baseline/build/lbm.exe demo --n 48 --steps 300 --threads 4 --interval 10 --out cpu_baseline/results/demo
./cpu_baseline/scripts/benchmark.ps1
```

`build.ps1 -Debug` builds with assertions and no optimization.
`build.ps1 -Serial` builds without OpenMP. Release uses `-O3 -march=native`,
without fast-math. Native builds must be recompiled on another CPU.

## Linux / TACC / portable CMake

```sh
cmake -S cpu_baseline -B cpu_baseline/build/release -DCMAKE_BUILD_TYPE=Release
cmake --build cpu_baseline/build/release -j
ctest --test-dir cpu_baseline/build/release --output-on-failure
cpu_baseline/build/release/lbm bench --n 128 --steps 100 --threads 1 --repeats 5
# Or compile directly with GCC:
g++ -std=c++17 -O3 -march=native -fopenmp cpu_baseline/src/main.cpp -o cpu_baseline/build/lbm
```

Use `-DLBM_OPENMP=OFF` for a strictly serial CMake build. CMake support is provided;
the recorded local tests use direct GCC builds, not a tested TACC/CMake run.

## Visual output

```powershell
py -3.12 -m venv cpu_baseline/.venv
./cpu_baseline/.venv/Scripts/python.exe -m pip install -r cpu_baseline/scripts/requirements.txt
./cpu_baseline/.venv/Scripts/python.exe cpu_baseline/scripts/render.py cpu_baseline/results/demo
```

The renderer reads actual simulation fields and produces `vortex.gif`,
`initial.png`, `final.png`, `volume.png`, and `energy.png`. Fixed color and arrow scales allow
meaningful comparison across frames. No simulation runs in the plotting script.
Open `results/demo/flow.vtk.series` in ParaView for a recognized time series,
then use the animation controls at the bottom and press Play. To color a flow
view by speed, use the coloring dropdown and choose `velocity` then `Magnitude`;
the `density` choice colors by density and is not the timestep control. Use the
Glyph filter with orientation `velocity` and a scale factor near 10 for arrows.
Open the `flow_*.vtk` files in ParaView for volume/slice/glyph/streamline
inspection. Density and all three velocity components are exported in lattice
units; lattice coordinates have unit spacing. Large VTK outputs are gitignored.

## Method and state contract

- D3Q27 includes every `(cx,cy,cz)` in `{-1,0,1}³`.
- Direction order: `q = (cx+1) + 3*(cy+1) + 9*(cz+1)`; rest is `q=13`.
- Weights are the product of 1D weights (`2/3` at zero, `1/6` at ±1).
  Thus rest/axis/edge/corner weights are `8/27`, `2/27`, `1/54`, `1/216`.
- `cell=x+Nx*(y+Ny*z)`; population offset `q*Ncells+cell` (SoA).
- `rho=sum(fq)`, `u=sum(fq*cq)/rho`, `cs²=1/3`.
- `feq=w*rho*[1+3(c·u)+4.5(c·u)²-1.5|u|²]`.
- BGK: `fpost=f+(feq-f)/tau`; kinematic viscosity `nu=(tau-0.5)/3`.
- Each step collides at the source then pushes to `(x+cx,y+cy,z+cz)` with
  periodic wrapping. Each destination population has one writer. A barrier
  precedes the buffer swap. Output buffers are pre-collision states at integer
  timesteps, the same state convention as separate collision then streaming.
- Two persistent float64 buffers use `432*Ncells` bytes (864 MiB at 128³),
  excluding runtime overhead and exports. There is no per-step allocation.
- Default `tau=.8`, vortex amplitude `.05`, initial Mach number at most ≈.087.
  Finite `tau>.5` is required but does not guarantee stability for arbitrary data.

The vortex uses `X=2πx/N`, etc., `ux=.05 sin(X)cos(Y)cos(Z)`,
`uy=-.05 cos(X)sin(Y)cos(Z)`, `uz=0`, and
`rho=1+3*.05²/16*(cos(2X)+cos(2Y))*(cos(2Z)+2)`.
The field varies in all three dimensions and evolves all three velocity components.
`--initial pulse` provides a small Gaussian density disturbance for comparison
with the project's original disturbance idea. Other fixtures: `rest`, `uniform`,
`shear`. Initial amplitudes are fixed for CLI reproducibility.

D3Q27 was selected to include body-diagonal transport in the 3D demo and give a
simple full tensor-product lattice. It costs 27/19 times as many populations as
D3Q19. No measured claim that it looks better than D3Q19 is made. Weight reference:
[primary research article, D3Q27 equation (11)](https://pmc.ncbi.nlm.nih.gov/articles/PMC3935150/).

## Correctness and measurement

See [thought_process.md](thought_process.md) for the engineering log and
[results/REPORT.md](results/REPORT.md) for measured results. The test suite checks
lattice moments, labeled routing, nonequilibrium collision, rest and moving
equilibria, independent AoS/pull reference agreement, serial/parallel agreement,
mass/momentum, analytic shear viscosity and grid convergence, decaying vortices,
density disturbances, and invalid state rejection.

Benchmarks time complete CPU timesteps with `steady_clock`. Allocation,
initialization, ten warmup steps, diagnostics, and output are excluded. Each
repeat resets to the same initial condition after warming. Per-cell finite-state
checks and the OpenMP region/barrier are included. Final mass, momentum,
positivity, finite state, and speed are checked outside timing. No diagnostics
or file writes occur inside the timed loop. Report median and min/max across
repeats, not just the best sample. `MLUPS = cells*steps/(seconds*1e6)`.

The benchmark runner records raw samples, summary CSV, hardware, OS, compiler,
flags, thread settings, source hashes, and executable hash. It runs configurations
sequentially. These are laptop wall-clock measurements, not a controlled HPC
performance claim. Record power mode/load/thermal conditions for formal repeats.
This Windows runtime warns that affinity is unsupported; environment requests
must not be interpreted as successful pinning.

## Fair future GPU comparison

The repository now includes D2Q9, D3Q19 channel, and D3Q19 free-surface CUDA
solvers. None is a matched implementation of this periodic D3Q27 baseline;
their timings alone cannot establish an apples-to-apples GPU speedup.
Implement the same D3Q27 equations,
float64 precision, initial field, dimensions, tau, boundaries, and timestep
count on the GPU first. Compare both single-thread CPU and best measured CPU
thread count. Time GPU kernels with device events and synchronize before reading
the elapsed result. Report transfers/setup/output separately and include a
second end-to-end measurement if relevant. Do not compare GPU float32 against
CPU float64 without explicitly labeling the precision change.

For numerical agreement, export a small grid with e.g.:

```powershell
./cpu_baseline/build/lbm.exe bench --n 8 --steps 20 --threads 1 --repeats 1 --dump cpu_baseline/results/reference_n8_t20.csv
```

The CSV includes every population, with 17 significant digits, in `q,z,y,x`
order. Compare the GPU at the same pre-collision timestep using both population
and macroscopic norms; allow small float64 rounding differences from FMA/order.
Do not substitute conservation alone for CPU/GPU agreement. No GPU speedup or
GPU numerical agreement has been measured in this baseline task.

Use `scripts/compare.py reference.csv candidate.csv` to compare population dumps
with default `atol=1e-12`, `rtol=1e-10`; coordinate order, finiteness, and row count
must match. It returns nonzero on a mismatch and reports maximum absolute and
relative L2 error. Set both tolerances to zero for exact comparisons.

`scripts/audit_outputs.py` cross-checks every demo VTK volume against mass/energy
diagnostics and every slice cell against its full-volume counterpart, then checks
the GIF frame count and PNG decoding. `scripts/finish.ps1` runs the supplemental
build checks, comparison, demo, rendering, audit, and report after benchmarking.

## Layout

| Location | Contents |
|---|---|
| `src/lbm.hpp` | CPU solver, lattice, initial fields, diagnostics |
| `src/tests.hpp` | Validation and simple independent reference |
| `src/main.cpp` | CLI, timing, CSV and VTK output |
| `scripts/` | Build, benchmark, rendering tools |
| `results/` | Raw measurements, validation logs, report, demo |
| `build/`, `.venv/` | Ignored local generated binaries/dependencies |

Rerunning commands overwrites matching result filenames. Use a new benchmark
`-Label` or demo `--out` directory to preserve earlier experiments.

The repository includes historical benchmark measurements and preview images.
Large demo volumes, slice CSV data, and their ParaView manifests are excluded;
run the demo command above to regenerate them before rendering or auditing.
