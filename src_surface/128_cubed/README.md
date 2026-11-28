# CUDA D3Q19 free-surface checkpoint

Independent, experimental single-phase free-surface solver. Default: a 128³ closed tank, a water block on one side, fixed-pressure atmosphere, downward gravity, and no obstacle. The existing `../../src_3D` is unchanged. Read [change.md](change.md) for the conceptual explanation.

## Build and run

From the repository root on an A100 (with CUDA/nvcc loaded):

```sh
make -C src_surface/128_cubed CUDA_ARCH=sm_80
make -C src_surface/128_cubed check CUDA_ARCH=sm_80
make -C src_surface/128_cubed memcheck CUDA_ARCH=sm_80
make -C src_surface/128_cubed run CUDA_ARCH=sm_80
```

Use `sm_90` on Vista/GH200 or `sm_86` on an RTX 3050. The executable is `src_surface/128_cubed/build/<architecture>/debug-0/surface`. `DEBUG=1` selects a separate debug build.

The default run advances 16,000 steps and writes every 1600 steps, including step zero and the final step: 11 snapshots. Output goes to `results/surface128/`. The output directory must be absent or empty so an older time series cannot be mixed with a new run. To rerun, choose a new output directory, for example:

```sh
make -C src_surface/128_cubed run CUDA_ARCH=sm_80 OUTPUT=../../results/surface_run2
make -C src_surface/128_cubed tank CUDA_ARCH=sm_80 STEPS=100 OUTPUT=../../results/surface_rest
```

`OUTPUT` is relative to `src_surface/128_cubed` when using these Make targets. `tank` disables gravity by default; `run` uses the dam scene and gravity -1.5625e-7 in lattice units. Gravity is along -z. The default relaxation time is 1. The initial water level is near z=64 and the dam block ends near x=42; exposed occupied sites begin as half-filled interface sites.

Direct invocation allows size, relaxation time, gravity, and output settings:

```sh
./src_surface/128_cubed/build/sm_80/debug-0/surface --dam --size 128 --steps 16000 --output-every 1600 --gravity -1.5625e-7 --tau 1 --output results/surface128_custom
./src_surface/128_cubed/build/sm_80/debug-0/surface --tank --gravity -1.5625e-7 --output results/surface128_settling
```

Direct executable output paths are relative to your current directory. Do not combine `--tank` and `--dam`. Run `--help` for options. Keep forces small: this is a low-Mach solver and stops if any wet cell reaches Mach 0.1, if populations become significantly negative/nonfinite, if topology breaks, or if interface fill exceeds the allowed temporary range [-0.25,1.25]. These guards detect failure; they do not prove physical accuracy.

## ParaView

Copy the entire output folder, including `flow.pvd` and every referenced VTI file.

1. Open `flow.pvd` and click Apply.
2. Select it, add **Contour**, choose **liquid_fraction**, and set the contour value to **0.5**.
3. Apply, show the contour as Surface, and hide the original volume if it obscures the mesh.
4. Color by Solid Color or velocity Magnitude. Reset Camera and play the time series.
5. For context, show the original dataset as Outline on a separate visible branch.

The contour is a geometric surface, not a photorealistic water material. At walls, the zero fraction in solid sites also closes the extracted occupied-water volume. At this resolution expect coarse geometry.

VTI uses raw appended Float64 binary data with UInt64 block sizes. Arrays are `density`, `velocity` (3 components), `liquid_fraction`, `liquid_mass`, `cell_type`, and `solid`. The type values are 0 gas, 1 liquid, 2 interface, 3 solid. Density and velocity in gas/solid are zero placeholders, not atmospheric measurements. Liquid fraction is clipped only in output; raw interface fill is `liquid_mass / density` at interface cells.

`diagnostics.csv` records total water mass, relative mass error, maximum speed/Mach, interface count, and minimum/maximum raw interface fraction. It is a small diagnostic log; 3D fields are binary VTI. `run.txt` records the configuration. Mass is checked at saved frames with relative tolerance 1e-9, while GPU field/topology guards run every step. The PVD is updated after every completed snapshot, so a failed run leaves a readable partial series; it must not be interpreted as a completed run.

## Implementation map

- `include/model.hpp`: shared per-cell numerical operations and geometry. D3Q19 BGK collision with Guo gravity; link-wise mass exchange; missing-population reconstruction at atmospheric density 1; halfway wall bounce-back; conversion proposals, topology repair, equilibrium refill, and excess redistribution.
- `main.cu`: GPU allocations, kernels and staged launches, CLI, validation, diagnostics, and output orchestration. Simulation updates run on the GPU; downloaded snapshots and diagnostics are processed on the host.
- `include/output.hpp`: binary VTI and PVD writing.
- `tests/host_checks.cpp`: CPU execution of the same per-cell stages for regression testing only; not a separate production solver.
- `tests/check_vti.py`: independent binary framing and content checks.

Each step runs collision → transport/mass exchange → conversion proposals → topology planning → refill newly activated cells → compute excess/recipient counts → gather redistributed mass → swap population buffers → validate. Separate launches in the default CUDA stream enforce stage ordering. Neighbor reads never depend on another thread's partially updated type. Newly wetted cells are initialized from old wet neighbors; no gas populations are evolved as air.

For interface–interface links, exchange is multiplied by the average bounded fill of the two cells; other wet–wet links use full exchange. Equal and opposite link updates conserve mass. Conversion uses a 0.001 density-scaled hysteresis. Excess is distributed equally among planned interface neighbors. If no recipient exists, that conversion is deferred. Interface cells can persist even if temporarily empty/full; this baseline does not implement every interface cleanup or directional redistribution refinement in the literature.

## Validation status

```sh
make -C src_surface/128_cubed host-check
```

Local checks cover lattice and forcing moments, a 100-step stationary flat interface, a 1,000-step 12³ gravity-driven case with type transitions, the reference 1,000-step 32³ dam case, the 128³ geometry and scaling parameters, simultaneous fill/empty conservation, and VTI/PVD contents. These host checks cannot detect CUDA compiler or device-specific issues.

`--check` executes a 12³ static-surface regression and a gravity-driven regression on the GPU. `memcheck` runs those through Compute Sanitizer. CUDA is unavailable in the local development environment, so those GPU checks must be run on TACC before relying on the solver. Quantitative hydrostatic/dam-break validation, grid convergence, and GPU performance measurements remain future work. No surface tension, air dynamics, inflow/outflow, or obstacle is included yet.

## Scaling from 32³ to 128³

The default scene now has 2,097,152 sites. The dam occupies x=1..42,
y=1..126, z=1..64 before exposed sites are classified as interface; the six
outer planes remain solid. The interface and solid shell stay one lattice site
thick, rather than becoming four sites thick. Water density, atmospheric density,
liquid fractions, and relaxation time remain unchanged.

We use nominal diffusive refinement of the previous scene:

| Parameter | Previous 32³ | New 128³ |
|---|---:|---:|
| Relative spatial step | 1 | 1/4 |
| Relative time step | 1 | 1/16 |
| Lattice gravity z | -1e-5 | -1.5625e-7 |
| Relaxation time | 1 | 1 |
| Steps for comparable duration | 1,000 | 16,000 |
| Snapshot interval | 20 | 1600 |
| Snapshots | 51 | 11 |

With dt proportional to dx², viscosity in lattice units stays constant and
lattice acceleration scales as dt²/dx, giving the factor 1/64 for gravity.
This aims to retain comparable Reynolds and Froude numbers while lowering
lattice velocities. See the discussion of diffusive scaling in
[this University of Geneva reference](https://access.archive-ouverte.unige.ch/access/metadata/3ddd79e4-9dfa-4acc-a640-3027993c0acf/download).
This is nominal scaling: integer dam boundaries and the one-site solid shell
mean effective dimensions do not scale by exactly four. It is not a demonstrated
grid-convergence result. Geometry and PVD timestamps are still in lattice units;
compare times after accounting for the 16-fold timestep scaling, not identical raw timestep numbers. The reduced snapshot count makes the animation coarser without changing the simulation updates.

The solver arrays use approximately **1.03 GiB of device memory**, excluding
CUDA runtime overhead. Each VTI contains approximately **128 MiB** of raw field
data; 11 files total approximately **1.375 GiB**, plus small headers/logs.
There are 64 times as many sites and 16 times as many timesteps: approximately
1,024 times as many site updates as the old full run, not a measured runtime ratio.
Host snapshot conversion and disk I/O also take time.

Start with a short GPU smoke run to a separate directory:

```sh
make -C src_surface/128_cubed run CUDA_ARCH=sm_80 STEPS=20 OUTPUT_EVERY=10 OUTPUT=../../results/surface128_smoke
```

Then use the normal `run` target for the complete scene. Host checks deliberately
retain the smaller dynamics tests; the full 128³ evolution is **not locally
validated** and must be checked on the GPU. `--size` alone changes geometry;
it does not automatically rescale gravity, duration, or output interval. To
reproduce the old case explicitly:

```sh
./src_surface/128_cubed/build/sm_80/debug-0/surface --dam --size 32 --gravity -1e-5 --steps 1000 --output-every 20 --output results/surface32_reference
```

This is the standalone 128³ variant. The original 32³ solver remains in the parent `src_surface/` directory, with its own Makefile and build directory.
