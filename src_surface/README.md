# CUDA D3Q19 free-surface solver

Interface-remnant cleanup, regression results, limitations, and rerun commands
are documented in [cleanup_notes.md](cleanup_notes.md). Rebuild before rerunning;
previous VTI recordings do not change when the source is fixed.

Independent, experimental single-phase free-surface solver. Default: a 32³ closed tank, a water block on one side, fixed-pressure atmosphere, downward gravity, and no obstacle. The existing `../src_3D` is unchanged. Read [change.md](change.md) for the conceptual explanation.

The free-surface demos share one executable. [config.hpp](include/config.hpp) contains the run settings, [scene.hpp](include/scene.hpp) defines solid geometry and initial water placement, [model.hpp](include/model.hpp) implements the numerical stages, and [output.hpp](include/output.hpp) writes the recordings. Select the setup with `--dam`, `--waterfall`, `--collision`, `--slide`, or `--spiral`. Use `--collision-offset` to shift the opposing blocks sideways. The spiral has two descending turns, a gravity-fed top reservoir, and an overflow into the closed basin. See the [demo index and replay commands](../results/README.md).

`--emptying-priority` selects the experimental topology rule associated with the upstream `surface32_priority_*` recordings. The presentation demos use the default rule, which compares the size of opposing fill and empty proposals.

## Build and run

From inside `src_surface/` on an A100 (with CUDA/nvcc loaded):

```sh
make CUDA_ARCH=sm_80
make check CUDA_ARCH=sm_80
make memcheck CUDA_ARCH=sm_80
make run CUDA_ARCH=sm_80
```

Use `sm_90` on Vista/GH200 or `sm_86` on an RTX 3050. The executable is `build/<architecture>/debug-0/surface`. `DEBUG=1` selects a separate debug build.

The default run advances 1,000 steps and writes every 20 steps, including step zero and the final step: 51 snapshots. Output goes to `../results/surface/` (the repository-level `results/surface/` folder when run from `src_surface/`). The output directory must be absent or empty so an older time series cannot be mixed with a new run. To rerun, choose a new output directory, for example:

```sh
make run CUDA_ARCH=sm_80 OUTPUT=../results/surface_run2
make tank CUDA_ARCH=sm_80 STEPS=100 OUTPUT=../results/surface_rest
```

`OUTPUT` is relative to `src_surface` when using these Make targets. `tank` disables gravity by default; `run` uses the dam scene and gravity -1e-5 in lattice units. Gravity is along -z. The default relaxation time is 1. The initial water level is near z=16 and the dam block ends near x=10; exposed occupied sites begin as half-filled interface sites.

Direct invocation allows size, relaxation time, gravity, and output settings. These output paths are relative to the current directory (`src_surface/` in this example):

```sh
./build/sm_80/debug-0/surface --dam --size 32 --steps 1000 --output-every 20 --gravity -1e-5 --tau 1 --output ../results/surface_custom
./build/sm_80/debug-0/surface --tank --gravity -1e-5 --output ../results/surface_settling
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
make host-check
```

Local checks cover lattice and forcing moments, a 100-step stationary flat interface, a 1,000-step 12³ gravity-driven case with type transitions, the default 1,000-step 32³ dam case, simultaneous fill/empty conservation, and VTI/PVD contents. These host checks cannot detect CUDA compiler or device-specific issues.

`--check` executes a 12³ static-surface regression and a gravity-driven regression on the GPU. `memcheck` runs those through Compute Sanitizer. CUDA is unavailable in the local development environment, so those GPU checks must be run on TACC before relying on the solver. Quantitative hydrostatic/dam-break validation, grid convergence, and GPU performance measurements remain future work. No surface tension, air dynamics, inflow/outflow, or obstacle is included yet.

## Run the three final-demo scenes

All three targets build and use the current shared CUDA solver. The old
`src_surface/128_cubed` copy has been removed; grid dimensions are runtime options.
From inside `src_surface/`:

```sh
make check CUDA_ARCH=sm_80
make demo-slosh CUDA_ARCH=sm_80
make demo-collision-offset CUDA_ARCH=sm_80
make demo-waterfall CUDA_ARCH=sm_80
```

Use `sm_90` for Vista or the appropriate architecture for your GPU.

| Target | Grid | Steps | Save every | Output under `results/` |
|---|---|---:|---:|---|
| `demo-slosh` | 64 × 32 × 32 | 16,000 | 80 | `demo_slosh/` |
| `demo-collision-offset` | 112 × 56 × 60 | 16,000 | 60 | `demo_collision_offset/` |
| `demo-waterfall` | 256 × 128 × 128 | 172,000 | 200 | `waterfall_refined_dense/` |

These reproduce the documented scene settings for the HTMLs in `final demo/`.
Slosh retains density and velocity fields for the renderer's diagnostic views;
the other two use `--surface-only`, as in the recorded runs. The targets only
run the simulation and write VTI/PVD output; they do not generate HTML.
See [results/README.md](../results/README.md) for renderer commands, substituting
the new output folder's `flow.pvd` for the original recording.

The waterfall target starts from rest, requiring no existing checkpoint. The
historical replay combined multiple runs with different sampling intervals; this
target uses a uniform 200-step interval (861 snapshots including step zero), so
it does not reproduce the historical 712-frame timeline exactly. It stops at the
last documented accepted step, 172,000, rather than the later failed attempt at
eight seconds. A full fresh run with the current solver still needs validation;
these Makefile targets are not evidence of successful GPU execution.

Choose new/empty output directories. Override each scene independently, e.g.:

```sh
make demo-waterfall CUDA_ARCH=sm_80 WATERFALL_STEPS=1000 WATERFALL_OUTPUT_EVERY=200 WATERFALL_OUTPUT=../results/waterfall_smoke
make demo-slosh CUDA_ARCH=sm_80 SLOSH_OUTPUT=../results/slosh_run2
```

The prefixes are `SLOSH_`, `COLLISION_`, and `WATERFALL_`, each supporting
`STEPS`, `OUTPUT_EVERY`, and `OUTPUT`. The waterfall also accepts
`WATERFALL_MACH_LIMIT` (default 0.1). Run `make` from inside `src_surface/`;
output paths in the Makefile are relative to that directory. The original `run` and `tank` targets keep their 32³ defaults
and their original `STEPS`, `OUTPUT_EVERY`, and `OUTPUT` variables.


### Waterfall run stopped at the Mach guard

`demo-waterfall` enables `--allow-spray-clusters`. An interface cell above the
bulk Mach limit can pass if it belongs to a detached component of at most four
positive-mass interface cells and its Mach is below 0.18. The check follows all
D3Q19 links in the component, including through slower members. Multiple detached
components can qualify in the same timestep. A component that touches liquid or
a solid does not qualify for this exception. Existing wall-spray checks still apply.

Rerun from `src_surface/` after clearing the previous partial recording from
`../results/waterfall_refined_dense`:

```sh
make demo-waterfall CUDA_ARCH=sm_90 WATERFALL_MACH_LIMIT=0.5 WATERFALL_ALLOW_HIGH_MACH=1
```

These flags opt into a bulk cutoff of 0.5 for visual inspection.
Use `sm_80` on Lonestar6. The run starts at step zero
because this target does not write restart checkpoints. The mass, population,
density, topology, and fill guards still apply.
