# Free-surface demo handoff

## Presentation demos

The recordings use the same free-surface CUDA solver. Open the HTML directly in Edge or Chrome. The files contain prerecorded solver output and need no CUDA access during playback.

| Demo | Recording under `results/` | HTML under `renderer/output/` | What to show |
| --- | --- | --- | --- |
| Shallow slosh | `demo_slosh/` · 64 × 32 × 32 · 201 snapshots · 3.23 s | `demo_slosh.html` | Switch among Liquid Surface, Speed, and Density during playback. Speed and Density start on the center XZ slice, with Volume still available. The fields exclude gas cells. |
| Head-on dam breaks | `demo_collision/` · 112 × 48 × 56 · 301 snapshots · 2.78 s | `demo_collision.html` | The central sheet peaks near 0.45 s, then collapses into two return waves. |
| Offset dam breaks | `demo_collision_offset/` · 112 × 56 × 60 · 268 snapshots · 2.27 s | `demo_collision_offset.html` | The fronts overlap along the center and sweep past each other on the sides. |
| Spiral flume | `demo_spiral/presentation/flow.pvd` · 80 × 80 × 96 · 759 snapshots · 26.02 s | `demo_spiral.html` | Watch the side spillway around 5–9 s and the main stream reach the lower exit around 24–26 s. |
| Slide and drain | `demo_slide/` · 112 × 48 × 64 · 309 snapshots · 2.62 s | `demo_slide.html` | Look through the side of the tank as water falls through the circular opening into the lower basin. |
| Waterfall and pillar | `waterfall_refined_8s_dense/flow_full.pvd` · 256 × 128 × 128 · 712 snapshots · 7.26 s | `waterfall_refined_dense.html` | The falling sheet strikes the downstream pillar. |

The straight slide and spiral empty into closed lower basins. The spiral's top supply is a finite gravity-fed reservoir. It used TRT with `tau=0.54` and kept the bulk Mach limit at 0.1. The last accepted snapshot is step 263,040. A later speed guard stop at step 263,067 cut short the planned 270,000-step run. The recording has both the upper spillway and the lower exit. Its peak relative mass error was `1.11e-14`.

The displayed times use Earth gravity and an assumed cell size of 20 mm for the slosh, 8 mm for the spiral, and 12 mm for the other new demos. These are qualitative free-surface demos.

The CPU and CUDA baselines were compared at six snapshots from steps 0 through 5,000 on the original 32³ dam break with `tau=.8` and lattice gravity `-5e-5`. All cell classifications and solid masks matched. The maximum absolute difference across saved density, velocity, liquid fraction, and per-cell mass values was below `9e-14`. This compares the shared baseline stages.

### Reproduce the new recordings

Run from the repository root with `surface` replaced by the path to the built executable. Choose a new output folder if the listed folder already exists. Use one line per command.

```text
surface --dam --size 32 --length 64 --fill-height 24 --side-gap 2 --slip-walls --reconstruct-wall-gas --move-droplets --allow-one-spray-cell --repair-spray-fill --repair-connected-fill --merge-wall-spray --wall-spray-grace 512 --tau .534369317712 --gravity -2e-5 --steps 16000 --output-every 80 --output results/demo_slosh
surface --collision --size 48 --length 112 --height 56 --fill-height 23 --side-gap 2 --slip-walls --reconstruct-wall-gas --move-droplets --allow-one-spray-cell --repair-spray-fill --repair-connected-fill --merge-wall-spray --wall-spray-grace 512 --tau .534369317712 --gravity -2.8e-5 --steps 15000 --output-every 50 --surface-only --output results/demo_collision
surface --collision --collision-offset 7 --size 56 --length 112 --height 60 --fill-height 24 --side-gap 13 --slip-walls --reconstruct-wall-gas --move-droplets --allow-one-spray-cell --repair-spray-fill --repair-connected-fill --merge-wall-spray --wall-spray-grace 512 --tau .534369317712 --gravity -1.65e-5 --steps 16000 --output-every 60 --surface-only --output results/demo_collision_offset
surface --slide --size 48 --length 112 --height 64 --fill-height 18 --side-gap 3 --ledge-length 72 --ledge-drop 12 --slip-walls --reconstruct-wall-gas --move-droplets --allow-one-spray-cell --repair-spray-fill --repair-connected-fill --merge-wall-spray --wall-spray-grace 512 --tau .534369317712 --gravity -1.4e-5 --steps 20000 --output-every 65 --surface-only --output results/demo_slide
python renderer/src/import_vtk.py results/demo_slosh/flow.pvd renderer/output/demo_slosh.html --fill-field liquid_fraction --step-seconds 0.00020192751093846088 --release-gate
python renderer/src/import_vtk.py results/demo_collision/flow.pvd renderer/output/demo_collision.html --fill-field liquid_fraction --step-seconds 0.00018506962075390406
python renderer/src/import_vtk.py results/demo_collision_offset/flow.pvd renderer/output/demo_collision_offset.html --fill-field liquid_fraction --step-seconds 0.00014206859694715124 --release-gate
python renderer/src/import_vtk.py results/demo_slide/flow.pvd renderer/output/demo_slide.html --fill-field liquid_fraction --step-seconds 0.00013086398382670817
```

The spiral presentation PVD references checkpoints' continuation folders and the original VTI sequence. Keep the relative paths under `demo_spiral/`. To rebuild the HTML, run the first line. The second line runs the scene from rest to the same endpoint with a uniform snapshot interval.

```text
python renderer/src/import_vtk.py results/demo_spiral/presentation/flow.pvd renderer/output/demo_spiral.html --fill-field liquid_fraction --step-seconds 0.00009892387336589958
surface --spiral --size 80 --height 96 --fill-height 17 --slip-walls --reconstruct-wall-gas --move-droplets --allow-one-spray-cell --repair-spray-fill --repair-connected-fill --wall-spray-grace 512 --trt --tau .54 --gravity -1.2e-5 --steps 263040 --output-every 480 --surface-only --output results/demo_spiral_rerun
```

## Earlier recordings and pillar development

The dam break and slosh, waterfall, and waterfall with a pillar use one CUDA D3Q19 free-surface solver in [src_surface](../src_surface/README.md). Choose the scene with the command-line flags in [main.cu](../src_surface/main.cu). Use `--dam` for the dam break, `--waterfall` for the elevated release, and `--waterfall --pillar` for the obstacle scene. Geometry and fluid parameters are separate options. The solver writes VTI fields and a PVD timeline. Python packages those snapshots into an offline HTML replay, and the browser draws the saved surface.

### Earlier recordings to keep

| Demo | Recording under `results/` | HTML under `renderer/output/` |
| --- | --- | --- |
| Shallow tank slosh | `surface_slip_side_gap_11000_tuned/` · 64 × 64 × 32, 11,000 steps | `surface_slip_side_gap_11000.html` |
| Smooth-ramp waterfall | `waterfall_smooth_ramp_18000/` · 64³, 18,000 steps | `waterfall_smooth_ramp_18000.html` |
| Refined waterfall with steel pillar | `waterfall_refined_pillar/` · 256 × 128 × 128, 118,400 steps | `waterfall_refined_five_seconds.html` |
| CUDA cleanup regression | [surface_cleanup](surface_cleanup/) · 32³, 5,000 steps | `surface_cleanup.html` |

The three current demo datasets and generated HTML are local artifacts. Share them separately if a teammate needs the raw fields or offline replay. The pillar checkpoint alone is about 789 MB. The cleanup regression is a checked-in reference.

To rebuild the saved demo HTMLs after copying the recordings locally, run from the repository root.

```text
python -m pip install -r renderer/requirements.txt
python renderer/src/import_vtk.py results/surface_slip_side_gap_11000_tuned/flow.pvd renderer/output/surface_slip_side_gap_11000.html --fill-field liquid_fraction --playback-seconds 7.333333
python renderer/src/import_vtk.py results/waterfall_smooth_ramp_18000/flow.pvd renderer/output/waterfall_smooth_ramp_18000.html --fill-field liquid_fraction --playback-seconds 10.3
python renderer/src/import_vtk.py results/waterfall_refined_pillar/flow.pvd renderer/output/waterfall_refined_five_seconds.html --fill-field liquid_fraction --step-seconds 4.2236169164933126e-05
```

## Current pillar run

The refined grid represents 5 mm per cell. Earth gravity maps to lattice gravity `-3.5e-6` with a physical timestep of `4.2236169164933126e-05` seconds. The run used `tau=0.534369317712`. The ramp uses interpolated reflection and conserves its net population flux. The pillar is fixed, downstream of the landing zone, with a no-slip boundary. The outer walls use free slip with air-pressure reconstruction at the contact line.

We went from a coarse dam break to a shallower slip-wall slosh, then to an elevated release on a smooth ramp. Moving the pillar downstream lets the water land on the floor before it hits the obstacle. The refined grid improved the falling sheet and impact detail. Later runs needed conservative handling of isolated droplets and interface-fill deficits. The simulation still checks mass, populations, density, topology, and fill. The bulk Mach limit remains 0.1, with bounded exceptions for compact spray and trace films.

The combined PVD has 278 verified snapshots and covers 5.00 physical seconds. The original 72,000-step run covered 3.04 seconds. The longer recording uses its prefix through step 51,999 and continues from the step-52,000 checkpoint. The restart overlaps matched byte-for-byte. The early recording has 400- and 800-step intervals; the resumed tail uses 400 steps, about 17 ms of simulated time. The combined `diagnostics.csv` includes bulk energy for the stages that logged it. Bulk RMS speed dropped from 0.24 m/s at 1.86 s to 0.122 m/s at 3.04 s and 0.052 m/s at 5.00 s. The pool was still moving at the end. The CUDA regression suite passed.

## Reproduce or extend

Build the current `src_surface` solver and run `--check` first. On Windows, the local NVIDIA GPU can run it natively with `nvcc` and the MSVC x64 build tools. In a Visual Studio x64 developer shell with `nvcc` on PATH, run `nvcc -std=c++17 -arch=sm_86 -O2 -lineinfo -Isrc_surface/include src_surface/main.cu -o src_surface/build/surface.exe` from the repository root. On Linux, run `cd src_surface && make CUDA_ARCH=sm_86`. Choose the architecture for your GPU.

The retained dataset includes checkpoints at step 52,000 (2.20 s) and 72,000 (3.04 s). Use the later checkpoint for a longer continuation. To reproduce the dense tail of the five-second replay, resume from `waterfall_refined_pillar/checkpoint_52000.bin` into a new output folder. In the commands below, replace `surface` with the freshly built executable path. Use one line per command in PowerShell.

```text
surface --waterfall --pillar --pillar-gap 49 --size 128 --length 256 --ledge-length 68 --ledge-drop 4 --fill-height 48 --side-gap 6 --slip-walls --reconstruct-wall-gas --move-droplets --allow-one-spray-cell --repair-spray-fill --repair-connected-fill --merge-wall-spray --wall-spray-grace 512 --tau .534369317712 --gravity -3.5e-6 --resume results/waterfall_refined_pillar/checkpoint_52000.bin --steps 118400 --checkpoint-step 72000 --output-every 400 --surface-only --output results/waterfall_refined_5s
python renderer/src/import_vtk.py results/waterfall_refined_5s/flow.pvd renderer/output/waterfall_refined_five_seconds.html --prefix-pvd results/waterfall_refined_pillar/flow.pvd --fill-field liquid_fraction --step-seconds 4.2236169164933126e-05
```

Step 118,400 is about 5.00 physical seconds. The resume starts at 2.20 s. The importer joins the old prefix and resumed tail only if the shared restart snapshot matches. A 400-step interval gives a saved surface about every 17 ms after the restart. For denser sampling before 2.20 s, rerun those earlier steps. Check the final PVD row, mass error, and bulk kinetic energy before declaring a run complete or the pool settled.

The five-second HTML is about 54 MB and contains all 278 snapshots. It stores the solid mask once and indexes only grid cubes that can intersect the water surface. The on-demand cache holds up to nine decoded fill frames (36 MiB), with additional memory for the mesh and rendering buffers. In headless Edge on this machine, the first frame appeared in about 1.1 seconds and 1× playback took about 6.6 seconds to show the 5.00 simulated seconds. Scrubbing and the optional surface smoothing control were also verified. Recheck browser performance after adding duration or snapshots.

## Denser 7.26-second pillar replay

Open `renderer/output/waterfall_refined_dense.html`. The full timeline is `results/waterfall_refined_8s_dense/flow_full.pvd`. It references the first 111 snapshots in `waterfall_refined_pillar/` and 601 snapshots from the continuation folders. Keep both folders and their relative paths when sharing raw data.

The HTML is 141 MB. In headless Edge, the first frame appeared in about 1.6 seconds and 1× playback took about 12 seconds to show the full 7.26 simulated seconds. Scrubbing and optional smoothing worked.

The continuation saved every 200 steps from step 52,000 (2.20 s) through 172,000 (7.265 s), or one snapshot every 8.45 ms of simulated time. All 167 overlapping snapshots matched the five-second recording byte-for-byte. The largest saved relative mass error was `5.19e-14`. Bulk RMS speed fell from 0.052 m/s at five seconds to 0.031 m/s at the end.

The solver used the same scene, gravity, viscosity, and bulk Mach limit. To continue past a few isolated speed failures, the solver now checks the entire detached interface component before repairing negative fill, with a four-cell bound. It can also transfer mass from an isolated over-limit interface cell whose fill fraction is at most `1e-4`. Both paths conserve liquid mass and are followed by the usual checks. The CUDA regression suite passed. The attempt at eight seconds stopped at step 172,200 on the mass-conservation check. The last verified checkpoint is `waterfall_refined_8s_dense/restart_172000/checkpoint_172000.bin`.

Rebuild the dense replay from the repository root.

```text
python renderer/src/import_vtk.py results/waterfall_refined_8s_dense/flow_full.pvd renderer/output/waterfall_refined_dense.html --fill-field liquid_fraction --step-seconds 4.2236169164933126e-05
```
