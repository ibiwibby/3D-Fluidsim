# Interface cleanup investigation

## Evidence from the uploaded recordings

The gentle 32-cubed run moved its half-filled front from x=10 to x=13
over 5000 steps. At tau=0.8 and gravity=-5e-5, the last saved step was
2100: the fastest cell was only 4.6% filled, with 16 gas neighbors, two
interface neighbors, and no full-liquid neighbors. Its speed was 0.0576,
versus 0.00380 in full liquid. This was not a renderer playback failure.

## Changes and rationale

An interface cell with no liquid neighbor, at least one interface neighbor,
and raw fill below 0.5 can propose conversion to gas. Existing topology
planning prevents conflicting liquid/gas conversions. Existing excess
redistribution transfers its mass to remaining interface neighbors. No
recipient means conversion is deferred; isolated water is not deleted.

Before positive-mass cleanup, an additional check computes a conservative
upper bound on each recipient's fill from all planned positive donations.
If any would exceed 1.2 times its density, that cleanup is deferred. Reads
use immutable plans and pre-redistribution mass, not other threads' results.
The 1.2 headroom is below the unchanged 1.25 validation limit. No speed
clamping or disabled validation is used. Cleanup is a subgrid approximation;
it conserves mass, but does not explicitly redistribute momentum and is not
a resolved-droplet model.

This follows the topology-aware, low-fill cleanup approach documented in
[OpenLB's 3D reconstruction implementation](https://openlb.gitlab.io/release/api/d2/d69/classolb_1_1FreeSurfaceInterfaceReconstructionPostProcessor3D.html).
No OpenLB source code or dependency is bundled. Our capacity check and tests
are specific to this implementation.

GPU failures now include the timestep. Mach failures additionally report
the fastest wet cell, coordinates, velocity, raw fill, and neighbor types.
CSV output separates maximum full-liquid and interface speeds.
The same changes are applied to the separate 128-cubed copy without changing
its refinement settings. Full 128-cubed dynamics have not been validated.

The HTML viewer defaults to Liquid surface and starts at step zero when
fraction data is present. Channel tracers are disabled for these datasets:
their existing integrator has no moving water/gas occupancy check.

## Experiments and validation

- A 0.1-fill-only cleanup delayed the tau=0.8 failure to step 2817.
- Unrestricted cleanup, and 0.5-fill cleanup without recipient checks,
  overfilled a recipient at step 433. These versions were discarded.
- With the recipient check, the 32-cubed tau=0.8, gravity=-5e-5 case
  completed 5000 CPU-executed steps using the shared numerical stages.
  Front positions at steps 1000/2000/3000/4000/5000: 15/19/22/24/25.
  Final maximum speed: 0.00235221. Final relative mass error: 2.88e-15.
  All per-step Mach, topology, population and interface-fill checks passed.
- More aggressive tau=0.6 and tau=0.7 trials still failed fill validation
  at steps 1797 and 498 respectively. Do not recommend these as stable presets.
- Host regressions cover static interfaces, moving dams, conservative cleanup,
  isolated-cell retention, shared-recipient capacity, conversion mass, and
  traversal-order independence. Binary VTI output is checked separately.
- The existing 251-frame gentle recording was rebuilt and Chrome playback,
  scrubbing, surface changes, fields and controls checked. This HTML still
  contains OLD simulation data, not output from the corrected GPU solver.

CUDA compilation, device execution, and Compute Sanitizer remain required on
Esteban's GPU. The CPU regression is not a GPU performance benchmark, and
these tests do not establish quantitative dam-break accuracy or sloshing.
`--check` now includes the same 32-cubed, tau=0.8, 5000-step case on the GPU;
the 128-cubed executable also uses 32 cubed for this regression.

## Reproduce

From the repository root in Linux/WSL:

```sh
make -C src_surface dam-regression
make -C src_surface CUDA_ARCH=sm_86
make -C src_surface check CUDA_ARCH=sm_86
make -C src_surface memcheck CUDA_ARCH=sm_86
./src_surface/build/sm_86/debug-0/surface --dam --size 32 --gravity -5e-5 --tau 0.8 --steps 5000 --output-every 20 --output results/surface_cleanup
```

Choose a new output directory. On Windows, after downloading the run:

```powershell
python renderer/src/import_vtk.py results/surface_cleanup/flow.pvd renderer/output/surface_cleanup.html --fill-field liquid_fraction
Start-Process renderer/output/surface_cleanup.html
```
