# Local CPU validation

Tested on the local macOS development machine with the system C++ compiler,
C++17 and `-O3`, using one serial execution thread. No CUDA runtime is linked.
These are correctness checks, not benchmark measurements.

## Requested dam-break/slosh scene

`make -C src_surface_cpu run` completed the default 64 × 32 × 32 case:

- 16,000 timesteps, saved every 80 steps.
- 201 full-field snapshots in `results/dam_break_cpu/`.
- All per-step solver guards passed.
- Largest saved relative water-mass error: 1.521851638155496e-14.
- Largest saved Mach number: 0.06421117036385796.
- No steps using the one-over-limit-spray-cell exception.
- `tests/check_output.py` accepted all 201 snapshots, their PVD references,
  binary framing, finite arrays, liquid-fraction bounds, masks, and mass.

The local recording is ignored by Git. It remains available on disk; a new run
must use an empty directory or a different `OUTPUT` path. HTML generation and
visual inspection are intentionally left to the next task.

## Shared baseline and historical GPU comparison

The new serial driver exactly matched the existing host harness for 300 small-grid
steps, checking every population, water mass, and cell type.

A separate 32³ run (tau .8, gravity -5e-5, 5,000 steps) passed all guards and
its six saved outputs passed the independent file/mass checker. However, a
strict comparison with the historical `results/surface_cleanup` CUDA recording
failed: step zero matched, while 32 classifications differed at step 1,000 and
92 at step 5,000. Solid masks matched. No cause has been assigned to this
mismatch, and the tolerance was not relaxed to conceal it.

Before reporting CPU/GPU speedup for equivalent results, generate a fresh GPU
recording with the current source and identical parameters, then compare the
fields with `tests/check_output.py --reference`. The production CPU driver shares
the numerical/output headers but ports the GPU driver's droplet/repair/control
code. Future driver changes must be mirrored and cross-backend comparisons rerun.

## Extended regression status

The broader serial port of the GPU regression suite was stopped during its
waterfall cases after the requested full dam-break run had passed. Its completed
static, droplet/repair, small-grid, 32³, 48³, and shallow-tank checks produced no
failure. The entire extended suite is **not** reported as passed.
