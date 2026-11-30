# CPU baseline results

Measured on 2026-11-18T08:58:31.5879979Z, 13th Gen Intel(R) Core(TM) i7-13700H,
14 cores / 20 logical processors,
Microsoft Windows 11 Home. RAM: 31.68 GiB.
Compiler: g++.exe (Rev3, Built by MSYS2 project) 13.2.0. Flags: `-std=c++17 -O3 -march=native -fopenmp (no fast-math)`.

## Timings

Each sample: 60 complete D3Q27 float64 BGK timesteps, tau=.8, periodic 3D
Taylor–Green vortex; 10 warmup steps then reinitialization, 5 timed repeats.
Allocation, initialization, validation and output are excluded. Inline finite-state
checks and thread synchronization are included. 100 measured samples total.

| Grid | 1-thread ms/step | Best tested threads | Best ms/step | Best MLUPS | CPU scaling | Two buffers MiB |
|---|---:|---:|---:|---:|---:|---:|
| 32³ | 4.999 | 14 | 1.102 | 29.74 | 4.54× | 13.5 |
| 64³ | 42.424 | 14 | 11.258 | 23.28 | 3.77× | 108 |
| 96³ | 118.673 | 4 | 46.100 | 19.19 | 2.57× | 364.5 |
| 128³ | 371.416 | 14 | 136.542 | 15.36 | 2.72× | 864 |

Full per-configuration medians and min/max: [summary.csv](benchmark/summary.csv).
Individual measurements: [raw.csv](benchmark/raw.csv).
Hardware, build/source hashes and environment: [environment.json](benchmark/environment.json).
Scaling plot: [benchmark.png](benchmark.png).

These are **CPU scaling measurements**, not GPU speedups. Best means the best
among thread counts 1, 4, 8, 14 and 20 tested here. The Windows libgomp runtime
reported affinity unsupported, despite requested binding settings. Threads were
OS scheduled. This laptop has mixed performance/efficiency cores. Power mode,
temperature and background load were not controlled. Run on an otherwise idle,
plugged-in target machine for formal CPU/GPU comparisons and retain timing spread.

## 96³ repeat: scaling is not stable across sweeps

A separate 3-repeat sweep was run after dependency setup and rendering finished,
using the same executable and 60-step workload:

| Threads | Median ms/step | Median MLUPS |
|---:|---:|---:|
| 1 | 197.192 | 4.49 |
| 4 | 72.593 | 12.19 |
| 8 | 54.261 | 16.31 |
| 14 | 50.352 | 17.57 |
| 20 | 42.591 | 20.77 |

The fastest tested setting changed from 4 threads in the first sweep to 20 in
the repeat. Thus the first table identifies winners **within that sweep only**;
it does not establish a generally optimal thread count. Both raw datasets are
retained. The cause of variability was not isolated: scheduling, thermals, power
and background activity were uncontrolled. Plotting dependency installation
overlapped an early portion of the first sweep; no other solver benchmark ran
concurrently. Do not use these laptop numbers as a definitive GPU speedup claim.
Rebenchmark on the intended target under controlled conditions.

Repeat data: [summary](confirmation_96/summary.csv),
[raw samples](confirmation_96/raw.csv), [environment](confirmation_96/environment.json).


## Numerical validation

- Release suite passed all checks; see [validation_release.txt](validation_release.txt).
- Unoptimized/assertion and serial-only builds also passed:
  [debug log](validation_debug.txt), [serial log](validation_serial.txt).
- All 13,824 exported populations on an 8³ grid at timestep 20 are bitwise
  identical between the OpenMP and serial-only release builds:
  [comparison log](build_comparison.txt).
- Quadrature moments through degree four; exact labeled streaming on 3x4x5 and
  1x2x3 grids; nonequilibrium collision fixture at tau=1.
- Rest and moving equilibrium remain invariant for 1000 steps.
- Independent two-pass AoS/pull reference agrees at tau=.6,.8,1,1.3 on a perturbed
  7x5x9 flow; mass and momentum conserved.
- One versus four threads is bitwise identical for 100 steps.
- Analytic shear relative errors: 1.633616%, 0.408510%, 0.102135% at Ny=16,32,64.
  Refinement ratios 3.99896 and 3.99969 demonstrate second-order convergence.
- Both 24³ vortex and density pulse remain finite, positive and conservative
  through 300 steps. Vortex kinetic energy decreases.
- Maximum absolute relative mass error across benchmark samples: 4.329e-15.
  Each sample also passed momentum, finite-state, positive-population and
  low-speed checks. These are stability/conservation checks, not general proof
  of physical accuracy for arbitrary flows.

## Demonstration and comparison artifacts

The demo command and renderer are documented in [../README.md](../README.md).
Generated assets in `demo/`: animation, initial/final slices, a 3D vector preview,
energy plot, diagnostics CSV, slice CSV, and full-volume VTK snapshots.
The 48³ demo completed 300 steps: mean kinetic energy decreased from 0.0003125
to 0.00001376335319, and final relative mass error was -2.0841e-14.
All 31 VTK volumes match diagnostic mass/energy; all 214,272 slice records match
the full volumes exactly; the GIF has 31 valid frames. See [output audit](output_audit.txt).

The existing CUDA implementation is 2D D2Q9. A matching 3D D3Q27 GPU implementation
is required before claiming acceleration. No GPU benchmark was run. Use the
same precision, workload and timing scope, and compare against both serial and
best measured multicore CPU. `scripts/compare.py` compares full population dumps
for future CPU/GPU checks.
