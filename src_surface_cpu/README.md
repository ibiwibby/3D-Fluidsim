# CPU free-surface dam break

## OpenMP version

Run the same slosh workload with a configurable thread count from `src_surface_cpu/`:

```sh
make run-threaded CXX=g++ THREADS=16
```

The default is four threads. `make threaded` builds `build/debug-0/surface_cpu_threaded`,
which accepts `--threads N` for direct runs. The OpenMP build requires a compiler
and runtime with OpenMP support. On macOS with Apple Clang and Homebrew `libomp`,
set `OPENMP_FLAGS="-Xpreprocessor -fopenmp -I$(brew --prefix libomp)/include -L$(brew --prefix libomp)/lib -lomp"`.

OpenMP splits each grid update pass into static blocks, with a barrier between
passes. Droplet handling, validation, and snapshot output run serially. The
threaded run writes VTI/PVD to `results/dam_break_cpu_threaded/` and records its
thread count in `benchmarks/cpu_threaded/summary.csv`. Clear the recording
directory or set `THREADED_OUTPUT` for a repeat. The timing logs are replaced
after a successful run. Use `make run` for the existing serial baseline.

## Serial baseline

This is a CPU baseline for the **smallest final-demo scene**: the single dam
whose subsequent motion is shown in `demo_slosh.html`. It is 64 × 32 × 32, not
the 112 × 56 × 60 opposing-dam scene. The default physics and geometry match
`make -C src_surface demo-slosh`: fill height 24, side gap 2, tau
0.534369317712, gravity -2e-5, free-slip walls, atmospheric contact-line
reconstruction, droplet transport, and the same interface repair options.

## Build and run

From the repository root on macOS or Linux/TACC with a C++17 compiler:

```sh
make -C src_surface_cpu
make -C src_surface_cpu check
make -C src_surface_cpu run
```

No CUDA, OpenMP, Python, or external libraries are needed to build or simulate.
Use `CXX=g++` or `CXX=clang++` if desired. On TACC use an appropriate CPU compute
allocation for the full run. No benchmark timing or scaling instrumentation is
added yet.

The default run takes 16,000 steps and saves every 80 steps, including step zero:
201 snapshots, approximately 804 MiB of field data. The output directory is
`results/dam_break_cpu/`. Existing nonempty output directories are rejected.
To run a short test without replacing that recording:

```sh
make -C src_surface_cpu run STEPS=200 OUTPUT_EVERY=40 OUTPUT=../results/dam_break_cpu_smoke
```

Makefile output paths are relative to `src_surface_cpu`. Direct executable paths
are relative to the current working directory, so pass `--output` explicitly:

```sh
./src_surface_cpu/build/debug-0/surface_cpu --steps 200 --output-every 40 --output results/dam_break_cpu_smoke2
```

`--baseline` selects the original 32³ configuration before applying command-line
overrides. This is useful for testing the original baseline and checking against CUDA recordings:

```sh
./src_surface_cpu/build/debug-0/surface_cpu --baseline --tau .8 --gravity -5e-5 --steps 5000 --output-every 1000 --output results/dam_break_cpu_reference
python3 src_surface_cpu/tests/check_output.py results/dam_break_cpu_reference --reference results/surface_cleanup
```

## Same physics and output, serial execution

`main.cpp` is a serial port of the current CUDA execution driver, including its
spray transport, guards, mass repairs, checkpoint logic, and regression cases.
`serial_runtime.hpp` provides ordinary host allocation/copies and loops that
visit each cell once per stage. Validation counters use serial old-value updates.
There is no device emulation, device allocation, CUDA dependency, threading, or
parallel execution. Kernels are ordinary C++ functions taking an explicit cell
index. The GPU's stage boundaries remain separate CPU passes.

The numerical headers (`config.hpp`, `scene.hpp`, `model.hpp`) and the actual
`output.hpp` writer are included directly from `../src_surface/include`; they
are not independent reimplementations. Driver-level droplet and repair code is
ported rather than shared, so future changes to those parts of `src_surface/main.cu`
must also be reviewed here. The CPU and GPU run the same intended algorithm,
but floating-point evaluation and GPU scheduling can produce differences;
bitwise identity or an identical long-run surface is not guaranteed.

The CPU preserves the same validation/snapshot host copies as the GPU driver.
This is a correctness-first baseline, not an optimized CPU solver. It should
not yet be used to claim a particular GPU speedup: later benchmarks need matching
settings, compiler policies, stage work, validation frequency, and I/O accounting.
Serial execution does not by itself guarantee the GPU wins for every grid size.

## Output compatibility

`flow.pvd` references `surface_XXXXXX.vti`. Files use the same raw appended binary
VTK ImageData format, array names, ordering, and lattice coordinates/timestamps:
`density`, `velocity`, `liquid_fraction`, `liquid_mass`, `cell_type`, and `solid`.
The diagnostics schema matches the CUDA output. `run.txt` identifies
`backend=serial_cpu` and records the scene configuration.

The existing `renderer/src/import_vtk.py` can consume these files unchanged.
For the later rendering step, point it at `results/dam_break_cpu/flow.pvd` and
use the slosh time conversion `--step-seconds 0.00020192751093846088`,
`--fill-field liquid_fraction`, and optionally `--release-gate`. This task does
not modify the renderer or the three-demo regeneration script.

## Checks

`make check` runs the serial versions of the CUDA regression cases, including
stationary water, moving interfaces, droplets, wall spray, and ramp cases.
It is a substantial CPU test suite. Output can be independently checked with:

```sh
python3 src_surface_cpu/tests/check_output.py results/dam_break_cpu
```

That checker uses only the Python standard library and validates PVD references,
six-field binary framing, finite values, classifications, fraction bounds, and
mass conservation. With `--reference`, it compares shared timesteps against a
full-field CUDA recording: masks/types exactly and other fields with an absolute
tolerance (default 1e-10). This provides an actual cross-backend check, rather
than assuming compatibility from similar-looking images.

### Local cross-backend comparison finding

The original 32³ case was run for 5,000 CPU steps with tau=.8 and gravity=-5e-5.
All six saved outputs passed format and mass checks. However, comparison against
`results/surface_cleanup` does **not** pass the strict field-equivalence test:
step zero matches, but 32 cell classifications differ at step 1,000 and 92 at
step 5,000. Solid masks and total mass agree. The cause has not been established;
this historical recording is not evidence that the current CPU and GPU builds
agree. Run the **current** CUDA source with matching settings on TACC and use
`check_output.py --reference` before claiming numerical equivalence or publishing
a performance comparison. The comparison tool deliberately fails on these
classification differences rather than hiding them with a loose tolerance.

`make -C src_surface_cpu shared-check` additionally verifies exact population,
mass, and classification equality with the existing independent host harness
for 300 steps of the small baseline. It does not replace a current GPU comparison.

See [validation.md](validation.md) for local run results and the unresolved historical GPU comparison.
