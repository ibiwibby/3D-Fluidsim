# 3D Fluid Simulation

Slide copy for the 13-slide final presentation. The order follows [layout.txt](layout.txt).

## Slide 1 — 3D Fluid Simulation

**3D Fluid Simulation**  
ECE 379K Final Project · Team Race Conditions

Harish Eakambaram  
Esteban Martinez  
Ibraheem Moin  
Akshat Mehta

3D fluid solver, offline browser replay, and a matched serial CPU, OpenMP, and CUDA benchmark.

[Midpoint deck, slide 1](../Race_Conditions_Checkpoint.pptx)

## Slide 2 — Project goal

**Original goals**

- Simulate 3D flow through a channel and around solid obstacles.
- Visualize how the flow changes over time.
- Compare correctness and performance across CPU and GPU versions.
- Explore different viscosities and ways to render the results.

**What we built**

- Body-force-driven flow around a stationary sphere in a periodic channel.
- A moving liquid surface for gravity-driven scenes.
- A matched slosh benchmark with fixed fluid parameters across execution backends.

[Midpoint deck, slide 2](../Race_Conditions_Checkpoint.pptx) · [3D channel solver](../../src_3D/README.md) · [Free-surface solver](../../src_surface/README.md)

## Slide 3 — LBM, D3Q19, and one timestep

- **Navier–Stokes** describes fluid motion through macroscopic fields such as velocity and pressure. **LBM** evolves directional populations on a grid and recovers those fields from them. At low Mach numbers, LBM recovers Navier–Stokes behavior in the continuum limit.
- **D3Q19** uses three spatial dimensions and 19 populations per site: one rest, six axis, and twelve face-diagonal directions. The midpoint used the same update cycle with D2Q9 in 2D.

| Timestep stage | What happens |
| --- | --- |
| Recover fluid fields | Sum the populations for density. Sum population × lattice velocity for momentum, then divide by density for velocity. Apply the half-step force correction when gravity is active. |
| Collide | BGK relaxes the local populations toward equilibrium. The relaxation time sets lattice viscosity. |
| Stream | Each site pulls incoming populations from its neighbors. |
| Update the free surface | Exchange liquid mass, update site types, and refill newly wetted sites. |
| Swap buffers | Make the streamed populations the current state for the next timestep. |

[Midpoint deck, slide 4](../Race_Conditions_Checkpoint.pptx) · [D3Q19 moments, collision, and streaming](../../src_surface/include/model.hpp#L106) · [CUDA timestep](../../src_surface/main.cu#L612) · [D3Q19 continuum-limit reference](https://arxiv.org/abs/1803.04937)

## Slide 4 — 2D demo: A spreading density disturbance

- Start with stationary fluid and raise the density in a central **4 × 4 patch** of a **64 × 64 grid**. Advance for **50 timesteps**.
- D2Q9 collision and streaming spread the disturbance across the periodic grid.
- The solver saves snapshots to CSV. A Python script turns them into an animation, with color showing density.
- The earlier **2 × 2** case checked the update rules. Its periodic symmetry cancels directional motion, so the larger grid shows how the disturbance evolves.
- The 64 × 64 GIF shows density. In the midpoint velocity GIF, arrows show velocity direction and magnitude.

**Media placement**

Leave the right half open for the GIF. The current [64 × 64 density animation](../../results/64x64/disturbance_density.gif) is a good fit. The [16 × 16 midpoint animation](../../results/16x16/disturbance.gif) is an alternative if you want to show the checkpoint artifact.

[Midpoint deck, slide 5](../Race_Conditions_Checkpoint.pptx) · [2D disturbance preset](../../src/README.md)

## Slide 5 — Extending the lattice to 3D

- The midpoint proposed D3Q27. The final solver uses **D3Q19**, adding the z dimension and streaming along 18 moving directions.
- The channel case uses a body force along x and supports periodic x boundaries or closed ends. Bounce-back reflects populations at no-slip walls and solid obstacles.
- The free-surface solver classifies sites as gas, interface, liquid, or solid and tracks the amount of water in each site. It uses atmospheric pressure to reconstruct missing populations at the interface.
- Boundary behavior depends on the scene. The waterfall ramp can use interpolated reflection, and wall conditions can be slip or no-slip.
- Save selected 3D timesteps as binary VTI snapshots with a PVD timeline.

**Media placement**

Leave the right half open for a D3Q19 lattice diagram, a channel view with the sphere, or a free-surface image.

[Midpoint deck, slide 6](../Race_Conditions_Checkpoint.pptx) · [Channel geometry](../../src_3D/README.md#flow-around-a-stationary-obstacle) · [Free-surface setup](../../src_surface/README.md)

## Slide 6 — 3D density and speed

- **Density** is the sum of the 19 local populations. It can stay near its reference value even when the water surface moves substantially.
- **Speed** is the velocity magnitude, `√(ux² + uy² + uz²)`. It makes moving regions easier to identify.
- Inspect one plane with a **slice** or spatial structures with a **volume** view. In the slosh viewer, both density and speed mask gas cells and solid sites.
- **Liquid fraction** is a separate field. The water surface lies near the crossing at **0.5**.
- Adaptive colors make small variations visible. Use the same color scale across frames when comparing magnitudes.

**Media placement**

Leave space for a density or speed image. Use matching times and camera angles if showing two views. Preserve the color legend so the scales are clear.

[Field extraction](../../src_surface/main.cu#L627) · [Viewer field sampling and masking](../../renderer/src/vtk_view.html#L461)

## Slide 7 — How the renderer works

| Viewer mode | How it draws the data |
| --- | --- |
| Liquid surface | Find grid cube edges where liquid fraction crosses 0.5. Interpolate and average crossings into a vertex per cube, connect neighboring vertices into faces, and use gradients for lighting normals. |
| Density or speed slice | Sample a plane through the tank and map its values to a color texture. |
| Density or speed volume | Sample the 3D texture along camera rays and blend color and opacity. Multiple samples per ray cost more per frame than drawing a slice. |

- The HTML viewer supports playback, scrubbing, and camera controls.
- The slosh replay includes density and speed. Offset slosh and waterfall export only surface data to reduce file size.

[Surface meshing](../../renderer/src/volume_replay.js#L64) · [Slice texture and geometry](../../renderer/src/vtk_view.html#L112) · [Volume shader](../../renderer/src/vtk_view.html#L215)

## Slide 8 — From VTK snapshots to WebGL playback

```text
CUDA simulation → VTI fields + PVD timeline → Python importer
→ Self-contained HTML → Browser playback → Three.js / WebGL frame
```

- **Data flow:** VTI files store the grid and fields. The PVD lists snapshot filenames and steps in order. Python embeds the selected fields, time metadata, viewer code, and Three.js in one HTML file. Playback interpolates between two stored times.
- **Camera:** Drag changes the orbit's azimuth and elevation. Scroll changes its distance. The perspective camera keeps looking at the tank's focus. A camera move changes the view and shading of the saved physical state. The time slider changes the state displayed.
- **Volume ray marching:** A fragment shader forms a viewing ray from the camera, clips it to the simulation box, samples the 3D field texture, and blends samples front to back. It stops at the box exit or when the accumulated opacity is nearly saturated.
- **Water-surface shading:** WebGL rasterizes the triangle mesh with Three.js `MeshPhysicalMaterial`. Transmission, a refractive index of **1.333**, and a prefiltered reflection environment give the water its appearance. Recursive ray tracing is absent from this mesh path.

[VTI and PVD output](../../src_surface/include/output.hpp#L15) · [Importer](../../renderer/src/import_vtk.py#L85) · [Camera and render loop](../../renderer/src/vtk_view.html#L598) · [Volume ray marching](../../renderer/src/vtk_view.html#L215) · [Water material](../../renderer/src/vtk_view.html#L270)

## Slide 9 — Three rendered 3D demos

| Demo | Grid and recording | What to show |
| --- | --- | --- |
| [Slosh](../../final%20demo/demo_slosh.html) | 64 × 32 × 32, 201 snapshots, **3.23 s** | A shallow water block collapses, reaches the far wall, and sloshes back. Switch from Liquid Surface to Speed or Density. |
| [Offset slosh](../../final%20demo/demo_collision_offset.html) | 112 × 56 × 60, 268 snapshots, **2.27 s** | Two laterally offset dam breaks collide where they overlap and sweep past each other on the sides. |
| [Waterfall and pillar](../../final%20demo/ibraheem_golden/waterfall_refined_dense.html) | 256 × 128 × 128, 712 snapshots through step 172,000, **7.26 s** | Water runs down an elevated ramp, falls into the lower basin, and spreads around the downstream pillar. |

- Slosh and offset slosh use a visual gate lift before recorded fluid motion begins. All durations are simulated time. The scenes illustrate qualitative behavior.
- The [shorter local waterfall export](../../final%20demo/waterfall_refined_dense.html) ends at step 38,400, about 1.62 s. Use the golden replay above to show the longer sequence. If it opens as a text pointer, fetch the Git LFS object before presenting.

[Recording details and reproduction commands](../../results/README.md#presentation-demos)

## Slide 10 — CUDA LBM engine optimizations

| CUDA implementation | What it does |
| --- | --- |
| One thread per lattice site, 128 threads per block | Run independent site updates in parallel within each pass. |
| Direction-major population storage | `f[direction * n + cell]` puts adjacent sites next to each other for a given direction, supporting coalesced memory access. |
| Pull streaming and buffer swaps | Preallocate `f`, `post`, and `next` once. Collision writes `post`. Streaming pulls from it into each thread's own site in `next`. Swap `f` and `next` pointers after interface updates to avoid copying the lattice. |
| Device-resident state | Skip collision for gas and solid sites. Read back five validation counters each timestep. Download full populations, site types, and masses at save points for host-side field extraction. Error and repair paths may read back more data. |

- Separate kernels run collision, transport, interface proposals, topology, refilling, excess redistribution, and finalization in order. With droplet transport enabled, its five passes run every eighth timestep.
- The benchmark measures the combined implementation. Individual optimization gains were not measured.

[Thread mapping and block size](../../src_surface/main.cu#L12) · [Population indexing](../../src_surface/include/model.hpp#L36) · [Collision and pull transport](../../src_surface/include/model.hpp#L111) · [Allocations](../../src_surface/main.cu#L312) · [Timestep and snapshot readback](../../src_surface/main.cu#L612)

## Slide 11 — Renderer optimizations

| Optimization | What the code does |
| --- | --- |
| Pack smaller frames | Surface-only VTI stores Float32 liquid fraction and a UInt8 solid mask. The importer compresses Float32 fields with zlib, quantizes eligible browser fraction data to one byte per site, and reuses repeated solid masks. Base64 embeds compressed data in HTML. |
| Restrict surface extraction | Precompute and delta-encode cubes that can intersect the surface based on which sites can be wet or dry. At runtime, skip cubes whose eight corners all lie on the same side of the threshold. |
| Decode near the playhead | Cache the two interpolation frames, one behind, and up to six fill frames or ten diagnostic frames ahead. Evict frames outside the window and cap concurrent decodes at four. |
| Reuse mesh buffers | Pack active vertices into existing typed arrays, upload only used ranges, and draw only active indices. Rebuild when simulation time or smoothing changes and reuse the mesh during camera motion. |
| Reduce drawing work | Draw only when the view changes, cap the pixel ratio at 1.5, and terminate volume rays at the box exit or near opacity saturation. |

[Surface-only VTI output](../../src_surface/include/output.hpp#L24) · [Compression, masks, and surface indexing](../../renderer/src/import_vtk.py#L143) · [Frame cache](../../renderer/src/vtk_view.html#L402) · [GPU buffer reuse and update ranges](../../renderer/src/volume_replay.js#L54) · [Dirty render loop and pixel ratio](../../renderer/src/vtk_view.html#L605)

## Slide 12 — CPU and CUDA benchmark results

- **Workload:** 64 × 32 × 32 slosh, 16,000 timesteps, 201 snapshots saved every 80 steps including step zero.
- **Platform:** TACC Vista, one NVIDIA GH200 Grace Hopper compute node with one Hopper GPU and a 72-core Arm Grace CPU, one hardware thread per core. Vista's 144-core Grace–Grace configuration is a separate node type.

| Backend | Total solver time | Mean timestep | Mean snapshot |
| --- | ---: | ---: | ---: |
| Serial CPU | 668.70 s | 41.565 ms | 17.97 ms |
| OpenMP, 72 threads | 119.32 s | 7.116 ms | 26.87 ms |
| CUDA | 5.13 s | 0.105 ms | 15.19 ms |

- **CUDA vs. serial CPU:** **130.4×** end to end and **395.0×** per timestep. **CUDA vs. 72-thread CPU:** **23.3×** end to end and **67.6×** per timestep.
- **CPU scaling:** 1, 2, 4, 8, 16, 24, 32, 48, and 72 OpenMP threads. The 72-thread run was fastest at **5.60×** the serial CPU's end-to-end speed and saved **6.64 s** versus 48 threads. Grid passes are parallel, while droplet processing, validation, and snapshots remain serial. The benchmark does not isolate their individual effect on scaling.
- **Timing scope:** Timestep time includes the solver update and validation. Snapshot time includes field extraction, diagnostics, and file writes. CUDA spent **3.05 s of 5.13 s**, about **60%**, on snapshots. That helps explain the gap between timestep and overall speedup.
- One run per configuration. Total solver time excludes HTML generation. The speedup denominator is each compared run's time, and the baseline is serial CPU unless otherwise labeled.

**Media placement**

Leave room for the [speedup plot](results/slosh_speedup.svg), [runtime plot](results/slosh_runtime.svg), and timing table. Use the compact table above on the slide and keep the [full timing tables](results/slosh_timing_table.svg) available for reference.

[Full measurements](results/slosh_timing_table.md) · [Source timing CSV](results/slosh_timings.csv) · [Benchmark timing definitions](../../benchmarks/README.md) · [TACC Vista hardware](https://tacc.utexas.edu/systems/vista/) · [Vista node specifications](https://docs.tacc.utexas.edu/hpc/vista/system/)

## Slide 13 — Thank you

**Thank you**  
Team Race Conditions  
Questions?

Free-surface solver · Browser replay · CPU and CUDA performance
