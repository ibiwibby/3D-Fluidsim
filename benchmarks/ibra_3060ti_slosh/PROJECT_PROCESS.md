# 3D Fluidsim project and presentation handoff

This handoff captures the free-surface work, the three presentation replays, the CPU comparison, and the local RTX 3060 Ti benchmark. Open the HTML files directly in Edge or Chrome on the presentation computer. The replays use saved solver output and can run without CUDA.

## Presentation lineup

| Replay | What to show |
| --- | --- |
| [Shallow slosh](../../final%20demo/ibraheem_golden/demo_slosh.html) | A 64 × 32 × 32 tank, 16,000 steps, 201 snapshots, and about 3.23 simulated seconds. Pause near wall impact, around 0.44 s, and switch between **Liquid Surface**, **Speed**, and **Density**. |
| [Long waterfall and pillar](../../final%20demo/ibraheem_golden/waterfall_refined_dense.html) | The elevated release runs down a smooth ramp, lands in the tank, and hits a downstream pillar. The long replay covers 7.26 simulated seconds with 712 snapshots. |
| [Offset dam breaks](../../final%20demo/ibraheem_golden/demo_collision_offset.html) | Two releases overlap in the middle and sweep past each other on the sides. The 112 × 56 × 60 run has 268 snapshots over 2.27 simulated seconds. Pause around 0.42 s to see the collision. |

The slosh and offset collision in `ibraheem_golden/` and the top-level `final demo/` start directly on the simulation. We tried an animated gate lift as an introduction and removed it after feedback. The [top-level pillar replay](../../final%20demo/waterfall_refined_dense.html) is the newer short rerun with 193 snapshots through step 38,400, about 1.62 seconds. Use the long copy in `ibraheem_golden/` for the full impact and settling sequence. The long HTML is 141 MB and uses Git LFS. Run `git lfs pull` or download it from its GitHub file page. The [CPU replay](../../final%20demo/dam_break_cpu.html) is also available for the benchmark discussion.

## What the code runs

The liquid scenes share one CUDA **D3Q19 free-surface lattice Boltzmann solver**. D3Q19 means a three-dimensional grid with 19 discrete velocity directions. Each timestep collides and streams the populations, tracks liquid mass and the liquid–air interface, and validates the state. The configuration supplies the grid, gravity, viscosity via the relaxation time `tau`, wall treatment, and output cadence. Scene geometry defines which cells start wet and which are solid.

- `--dam` starts one raised block of water.
- `--collision --collision-offset 7` starts two sideways-shifted blocks.
- `--waterfall --pillar` adds an elevated reservoir, ramp, and downstream obstacle.

We change a scene's initial layout and physical settings with flags. A new shape such as the ramp or spiral also needs geometry and boundary code. The numerical stages live in [`model.hpp`](../../src_surface/include/model.hpp), the geometry in [`scene.hpp`](../../src_surface/include/scene.hpp), the settings in [`config.hpp`](../../src_surface/include/config.hpp), and the CUDA driver in [`main.cu`](../../src_surface/main.cu).

## How the water and viewer improved

1. The original work fixed thin interface remnants that could cause a 32³ dam-break run to stop. The cleanup transfers mass conservatively. The baseline still checks mass, populations, density, topology, fill, and speed.
2. We moved from a cube to a shallower free-slip slosh tank and lowered the lattice viscosity. Free slip lets fluid move along the outer walls with less tangential drag. The slosh uses a 64 × 32 × 32 tank, `tau=0.534369317712`, and lattice gravity `-2e-5`. Speed and Density open on a center XZ slice, and Volume is available. Empty gas placeholders are excluded from those field views.
3. The flat waterfall became a smooth ramp with interpolated reflection. For the pillar version, we moved the obstacle downstream so the sheet lands before hitting it and refined the grid to 256 × 128 × 128. The long version resumed verified checkpoints to extend the motion. Its last accepted frame was step 172,000. A mass-conservation stop cut short the planned eight-second run after that frame.
4. The browser builds a surface from the saved liquid fraction and shades it with reflection and transmission. The solver determines how the water falls and spreads. The material helps you see the surface tilt and ripple. The renderer uses Three.js and WebGL to draw it, and moving the camera has no effect on the saved simulation.

The data flows from **CUDA solver → VTI fields and PVD timeline → Python exporter → offline HTML**. A replay interpolates between saved fields. More snapshots improve temporal sampling and increase storage and decode work. We reduced repeated solid-mask data, indexed cubes that can intersect the surface, and prefetched fields to keep the slosh views responsive. The HTML clock maps solver steps to the chosen physical scale. The playback-rate control changes how quickly you watch that clock. The demos show qualitative flow behavior. Their time mapping and mass checks alone do not establish quantitative agreement with a laboratory tank.

## Speed guard and restart notes

The presentation runs retain a bulk Mach limit of 0.10. `--allow-one-spray-cell` permits one qualifying detached interface cell per step below Mach 0.18. Two qualifying cells, or a single over-limit bulk cell, can still stop the run. The CUDA solver also has bounded wall-spray allowances and mass-conserving repairs for specific detached remnants. Inspect the failure's step, cell type, fill, Mach, and neighbors before changing a setting.

The newer source also has an experimental `--allow-spray-clusters` path used by the fresh waterfall target. The benchmark uses the standard slosh flags. Use a new output directory for each run, and treat a recording from a stopped run as ending at its last accepted frame. The exporter checks overlap when joining restart segments.

## CPU baseline and CUDA benchmark

There are two checks worth distinguishing when presenting the CPU work.

- The **local shared-stage check** compared the host harness and CUDA on the original 32³ dam break with `tau=.8` and lattice gravity `-5e-5`. Across six saved steps from 0 through 5,000, cell types and solid masks matched exactly. The maximum absolute field difference was below `9e-14`.
- The **separate CPU application** in [`src_surface_cpu`](../../src_surface_cpu/README.md) shares the numerical headers and VTI writer and ports the CUDA driver logic. It has serial and OpenMP modes. Its own validation report records a mismatch against an older CUDA recording. It still needs a fresh full-field comparison under matching settings before claiming parity for the presentation slosh or a particular CPU-to-GPU speedup. The earlier 32³ host-harness check does not cover this full driver.

The local benchmark used commit `58a502a` and the same solver arguments as `make demo-slosh`. This machine had an **RTX 3060 Ti**, so the build used `sm_86` with CUDA 13.2.78 and MSVC x64 on Windows. It ran 16,000 steps and saved 201 snapshots.

| Metric | Local result |
| --- | ---: |
| Total solver time | 10.204 s |
| Timestep total | 7.412 s |
| Timestep mean / median / p95 | 0.463 / 0.454 / 0.606 ms |
| Snapshot total / mean | 2.388 s / 11.879 ms |
| Timestep throughput | 141.5 million lattice-site updates/s |

See [summary.csv](cuda/summary.csv), [timings.csv](cuda/timings.csv), and the [benchmark guide](../README.md). Timestep timing includes validation and repairs. Snapshot timing includes extraction, GPU downloads, diagnostics, and writes. For a 3070 Ti comparison, match the configuration and cadence and report the hardware, OS, and compiler. The raw local VTI data lives under `results/ibra_3060ti_slosh/`.

## Experiments outside the lineup

- The straight slide drained into a closed catch basin. Its motion mostly followed one slope, so we explored a more three-dimensional route.
- The two-turn spiral had a top reservoir, a banked flume, a side spillway, and a bottom pool. The replay reached the lower exit and ran 26.02 seconds. Earlier trials highlighted staircase drag, overflow, and speed-guard stops.
- The rectangular staircase started with two opposed chutes and a finite top reservoir. The four-flight version narrowed the channels and added a metered inlet that records the accepted water mass. Its 17.4-second replay reaches the lower outlet near 12.8 seconds. Some splash bypasses the turns. The staircase is outside the presentation lineup, and its source and generated replay are local work. No performance claim depends on it.

## A short walkthrough to rehearse

Start with the slosh to explain what the solver stores. Switch to Speed to find the moving front, then Density to show the modeled liquid's small density variations. Use the pillar to show solid boundaries and a moving free surface. End with the offset collision to show two flows interacting. For performance questions, distinguish the timestep loop from snapshot extraction and writing, and describe the host-harness comparison separately from the full CPU benchmark.
