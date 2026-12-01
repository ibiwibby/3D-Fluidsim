# Slosh benchmark

Run the serial CPU and CUDA versions on the same TACC node when comparing their
performance. The defaults use the 64 × 32 × 32 slosh scene, 16,000 timesteps,
and 201 snapshots (save every 80 steps, including step zero). From the repository
root on Vista:

```sh
(cd src_surface_cpu && make run)
(cd src_surface && make demo-slosh CUDA_ARCH=sm_90)
```

The default recording directories are `results/dam_break_cpu/` for CPU and
`results/demo_slosh/` for CUDA. Clear any previous recordings in those two
directories before rerunning, since the solvers require empty output directories.
Use the same directory names when copying the recordings back for HTML generation.
Both targets accept `BENCHMARK_DIR` to redirect timing logs. The default log
directories are `benchmarks/cpu/` and
`benchmarks/cuda/`. A successful run replaces its backend's previous logs. Keep
runs sequential and back up any logs you want to retain. A failed simulation
leaves the previous logs in place.

`timings.csv` records each completed timestep and saved snapshot in nanoseconds.
Timestep time includes the solver's validation and repairs. Snapshot time includes
field extraction, GPU downloads where applicable, diagnostics, and VTI/PVD output.
Step zero contributes a snapshot sample only.

`summary.csv` includes counts, elapsed time, means, medians, and nearest-rank 95th
percentiles. Total solver time includes setup and cleanup and excludes writing the
timing logs. Divide the CPU timestep mean by the CUDA timestep mean for timestep
speedup, or divide their total solver times for end-to-end speedup. Per-site
figures use all 65,536 lattice sites, counting each D3Q19 site once. For a fair
comparison, use the same step count and output cadence and record the hardware
and build flags alongside results.

For an OpenMP CPU comparison, run `make run-threaded CXX=g++ THREADS=16`
from `src_surface_cpu/`. Its logs go to
`benchmarks/cpu_threaded/` and `summary.csv` reports `cpu_threads`. Back up the
threaded logs before changing the thread count if you want a scaling series.

## Local CUDA result

The slosh benchmark from commit `58a502a` ran on an **RTX 3060 Ti (8 GiB)** under Windows with NVIDIA driver `610.88`. The native build used CUDA `13.2.78`, MSVC x64, and `-arch=sm_86 -O2 -lineinfo`. It ran the same solver arguments and output cadence as `make demo-slosh`.

| Metric | Result |
| --- | ---: |
| Timesteps / VTI snapshots | 16,000 / 201 |
| Total solver time | 10.204 s |
| Timestep total | 7.412 s |
| Timestep mean / median / p95 | 0.463 / 0.454 / 0.606 ms |
| Snapshot total / mean | 2.388 s / 11.879 ms |
| Timestep throughput across all lattice sites | 141.5 million site updates/s |

Timing files are in [`benchmarks/ibra_3060ti_slosh/cuda/`](ibra_3060ti_slosh/cuda/). The recording and diagnostics are in `results/ibra_3060ti_slosh/`. Use this row as the local Windows reference when the RTX 3070 Ti result is available. Record its OS and compiler alongside its timings.

See the [project and presentation handoff](ibra_3060ti_slosh/PROJECT_PROCESS.md) for the demo lineup, solver changes, and CPU baseline status.
