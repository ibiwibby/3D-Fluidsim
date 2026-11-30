# CPU baseline engineering log

This records design decisions, experiments, observations, and results, rather
than private deliberation. All work is isolated in `cpu_baseline/`.

## 2026-11-18 — inspection and scope

The existing project implements a double-precision CUDA D2Q9 checkpoint with
periodic boundaries. Its current disturbance is a strong density jump on a 2D
grid. A separate 3D CPU baseline is needed before a fair 3D GPU comparison.
Existing unrelated working-tree files were preserved.

Selected D3Q27, BGK collision, float64, periodic boundaries, a low-Mach 3D
Taylor–Green vortex, and an optional gentle Gaussian density pulse. This keeps
the core method close to the CUDA checkpoint while making the demonstration
three-dimensional. Body-diagonal directions and tensor-product weights motivated
D3Q27; a visual D3Q19-versus-D3Q27 comparison was not performed. No walls,
obstacles, forcing, free surfaces, or turbulence model are claimed.

## Implementation

Implemented a fused collision/push-streaming CPU loop with two persistent SoA
buffers. This avoids a separate full population streaming pass. OpenMP splits
z planes statically; the periodic map is bijective for each direction, so writes
are disjoint. Single-thread mode remains available, along with a build that does
not link OpenMP. Release compiler flags enable native optimization but preserve
finite-value checking (no fast-math).

Added CSV field diagnostics, full VTK volume snapshots, three central slice
exports, a plotting script, and full population dumps for future GPU comparison.
Benchmarks reset the initial condition after warmup and time only full timesteps.
The actual thread-team size is checked; no speedup is inferred from requested
thread counts alone.

## Correctness experiment results

Initial release suite passed. Independently structured AoS collision plus pull
streaming agrees with the fused implementation at four tau values. A moving
uniform equilibrium survives 1000 steps. One versus four threads produces
bitwise-identical populations. Asymmetric 3x4x5 routing avoids the direction
aliasing problem of the original 2x2 checkpoint; a 1x2x3 case covers short axes.

Analytic shear decay at tau=.8, amplitude=.001:

| Ny | Timesteps | Relative amplitude error | Improvement |
|---:|---:|---:|---:|
| 16 | 64 | 0.01633616 | — |
| 32 | 256 | 0.00408510 | 3.99896x |
| 64 | 1024 | 0.00102135 | 3.99969x |

The equal dimensionless decay-time experiment demonstrates approximately
second-order convergence and checks the viscosity relation. It is stronger
evidence than rest-state preservation alone. The 24³ vortex and pulse runs
preserved mass to about 2.1e-14 relative error after 300 steps.

## Environment and practical findings

Local compiler: MSYS2 UCRT64 GCC 13.2.0. CPU: Intel Core i7-13700H,
14 physical cores / 20 logical processors; Windows 11; approximately 32 GiB RAM.
Sandbox writes/launches initially failed even within the designated workspace;
authorized elevated tool execution allowed compilation and measurement. No
project implementation was moved outside `cpu_baseline`.

The Windows libgomp runtime reports that affinity is unsupported. The first
benchmark matrix requested `OMP_PROC_BIND=TRUE` and `OMP_PLACES=cores`, but those
requests were not honored. Results therefore reflect OS-scheduled threads.
This must accompany any interpretation of scaling on the hybrid CPU.

Benchmark matrix, demo generation, and additional build checks are documented
in [results/REPORT.md](results/REPORT.md), with raw artifacts retained alongside it.

## Completed benchmark experiments

First sweep: 32³, 64³, 96³, 128³; 1, 4, 8, 14, 20 threads; 60 measured steps;
10 warmup steps; five repeats (100 samples). Median single-thread ms/step were
4.999, 42.424, 118.673, 371.416. Fastest within-sweep medians were 1.102, 11.258,
46.100, 136.542 ms/step, respectively. The memory footprint of the two 128³
population buffers was 864 MiB. All measured endpoints passed conservation,
finite-state, positive-population, and low-speed checks.

The 96³ high-thread results were unexpectedly slow and variable, so a separate
three-repeat sweep was run after setup/rendering finished. Its median ms/step
at 1/4/8/14/20 threads were 197.192/72.593/54.261/50.352/42.591. The fastest
setting changed from 4 threads to 20. This refutes a general recommendation
based on the first sweep. Both datasets are preserved; the cause of noise was
not isolated. Power, thermals, affinity and external load were uncontrolled.
Plotting dependency installation overlapped the early first sweep. The followup
contains no concurrent dependency installation or rendering. Measurements are
exploratory local baselines, not controlled hardware performance claims.

## Final build and artifact verification

Release/OpenMP, debug/assertion, and release/serial-only suites all passed.
An 8³, 20-step full-population export matched bitwise across separate serial and
OpenMP builds (13,824 values). No GPU code/library is part of the implementation.
No sanitizer or TACC execution is claimed.

Generated a 48³ vortex over 300 steps with 31 snapshots. Initial/final mean
kinetic energy: 0.0003125 / 0.00001376335319. Final relative mass error:
-2.0841e-14. Generated fixed-scale slice animation, initial/final images,
full-volume vector preview and energy plot; inspected the initial slice and 3D
preview images. Audited all VTK volumes against diagnostic mass/energy and all
214,272 slice records against their volume cells. All matched; GIF contains 31
frames and all PNGs decode.

Delivered source, portable build definition, build/run scripts, raw timing CSVs,
environment/source hashes, test logs, report, demo exports and comparison helper.
Future GPU work must reproduce the D3Q27 state contract and timing scope before
claiming acceleration; the existing D2Q9 CUDA checkpoint is not a matched workload.

## ParaView startup repair

The downloaded ParaView 6.2.1 Windows MPI edition failed to remain open.
Inspection of vtkParallelMPI-pv6.2.dll confirmed its dependency on msmpi.dll;
that runtime was absent from both System32 and the ParaView directory. Installed
Microsoft MPI v10.1.3 from the official Microsoft download, after verifying a
valid Microsoft Corporation Authenticode signature. Installer returned exit code
0 and System32/msmpi.dll is now present. This is a visualization dependency;
the CPU solver does not depend on MPI. The downloaded installer is gitignored
under tools/paraview_repair/.
