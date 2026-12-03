# Final Project Report — ECE 379K

We built a three-dimensional fluid simulator with serial CPU, OpenMP, and CUDA execution, plus an offline browser viewer for exploring the saved motion of water.

**Team:** Race Conditions  
**Members:** Harish Eakambaram (he3837), Esteban Martinez (ecm3338), Ibraheem Moin (im22439), Akshat Mehta (anm5453)  
**Repository:** https://github.com/ibiwibby/3D-Fluidsim    
**Date:** December 7, 2026

## 1. Summary

We progressed from a small two-dimensional CUDA demonstration to three-dimensional channel flow and moving-water scenes. Users can simulate a collapsing water block, two offset dam breaks, or water falling down a ramp around a pillar, then rotate, scrub, and inspect the saved result in a self-contained HTML viewer. The browser displays recorded physics; it does not rerun the solver.

Our September 21 proposal set this success criterion: “We will consider the project successful if the simulator produces stable three-dimensional flow through a channel and around at least one solid obstacle, preserves total simulated mass within 0.5%, and produces CPU and GPU results that agree within 1% for the same test case.” We **partly met** this criterion. Our saved 64³ periodic-channel run around a stationary sphere completed 12,000 steps on an NVIDIA A100-PCIE-40GB with checks passing and maximum logged relative mass error of **6.666e−13**, or **6.666e−11%**, well below 0.5%. This is one recorded run, with 61 saved states; its log does not retain the compiler version or exact build command. We still need a matched current CPU/GPU comparison that evaluates the proposal's 1% agreement requirement. Section 5 separates these three acceptance conditions. We did not set a numerical speedup target in the proposal.

For our slosh workload on TACC Vista's GH200 node, our recorded serial CPU, 72-thread OpenMP, and CUDA solver times are **668.700 s, 119.322 s, and 5.128 s**, respectively: **130.41× CUDA/serial speedup** and **23.27× CUDA/OpenMP speedup**. Each configuration ran once on a 64 × 32 × 32 lattice for 16,000 timesteps with 201 snapshots. These are observed timing ratios, conditional on resolving numerical equivalence, not validated equal-accuracy speedups. Section 4 and Appendix A give provenance and build limitations.

Parallel lattice updates were effective, but output became dominant: CUDA snapshot processing consumed **3.054 s, or 59.6%** of its total. This measured aggregate includes transfers, host field extraction, diagnostics, and file output; it does not establish which of those operations is the bottleneck.

## 2. What we built

The early `src/` implementation uses D2Q9. `src_3D/` extends the lattice to D3Q19 and adds forced channel flow, walls, and a stationary sphere. The final `src_surface/` solver tracks gas, interface, liquid, and solid sites; `src_surface_cpu/` provides serial and OpenMP versions sharing its numerical headers.

Our final demos are:

| Replay | Recorded input and content |
|---|---|
| `final demo/demo_slosh.html` | 64 × 32 × 32, 201 frames; collapse and return slosh, with density/speed views. |
| `final demo/demo_collision_offset.html` | 112 × 56 × 60, 268 frames; two offset releases interact. |
| `final demo/ibraheem_golden/waterfall_refined_dense.html` | 256 × 128 × 128, 712 accepted frames through step 172,000; ramp, falling sheet, and pillar. |

These dimensions and frame counts describe our saved demos; we did not use the larger scenes as performance samples. The top-level waterfall is the shorter 193-frame recording through step 38,400. Surface-only exports reduce payload for the larger scenes. `results/` also retains earlier channel and surface experiments, including alternative relaxation times and interface policies; those are development artifacts, not a controlled parameter study.

The following architecture diagram uses only monochrome text. The backends are alternatives; the renderer runs afterward.

```text
                  Configuration + procedural scene
                               |
                    CPU main/control thread
                +--------------+-------------------+
                |                                  |
       CPU execution backend                CUDA execution backend
  serial loop OR OpenMP worker team      main thread launches ordered kernels
  static cell partitions + barriers                |
                |                         GPU threads: one per site
  host f/post/next, mass/type arrays     device f/post/next, mass/type arrays
                |                         scratch/proposal/droplet arrays
                |                                  |
                |                   blocking D2H validation counters each step
                |                   blocking D2H fields at snapshot points
                +----------------+-----------------+
                                 |
                    main thread: diagnostics + VTI/PVD writes
                                 |
                       files (no producer/consumer queue)
                                 |
                  Python importer: compressed embedded fields
                                 |
                 HTML / browser JS main thread and decode tasks
                     frame cache -> mesh / texture buffers
                                 |
                          browser GPU: WebGL
```

**Division of work.** In CUDA mode the CPU owns configuration, allocation, launches, validation decisions, exceptional repairs, and output. The GPU executes collision, pull transport, interface proposals, topology, refill, excess redistribution, and finalization, followed by validation. Droplet transport adds ordered passes every eighth step. Direction-major populations use `f[direction * n + cell]`, with 128 CUDA threads per block. Initialization runs on the device. Explicit blocking `cudaMemcpy` calls return validation counters each timestep and populations, masses, and types at snapshots; exceptional repair/checkpoint paths also copy data to the device. Host storage uses ordinary vectors, not pinned or unified memory. There is no explicit transfer/computation overlap or asynchronous writer. The default stream orders dependent kernels; blocking readback makes the CPU wait. See `src_surface/main.cu:312`, `:528`, `:612`, and `:627`.

OpenMP parallelizes ordinary grid passes with static scheduling and an implicit barrier at each pass boundary (`src_surface_cpu/serial_runtime.hpp:17`). Droplet handling, validation, repairs, and snapshots stay serial. Python packages VTI/PVD recordings; browser JavaScript manages playback and cached frames, while WebGL renders surfaces, slices, and volumes. Async decoding is not an explicitly implemented Web Worker pool.

**Shared data and what makes it safe:**

| Shared data | Reached by | Protection and reasoning |
|---|---|---|
| Configuration, lattice directions, geometry | CPU workers / GPU threads | Immutable during each pass. |
| Populations `f`, `post`, `next` | All lattice workers | Separate read/write buffers; each thread writes its own site. Pull streaming avoids competing destination writes. Ordered passes/barriers precede reuse. |
| Mass, type, proposal, planned type, recipient and excess arrays | Lattice workers | Staged proposals and per-site outputs separate neighborhood reads from committed updates. Pass boundaries publish the completed stage. |
| Droplet proposal, claim, receive, and commit data | CUDA threads; serial CPU driver | Separate ordered passes resolve competing destinations before movement; CPU counterpart runs serially. |
| Validation counters | CUDA threads and host | GPU atomic updates; host reads after blocking device-to-host copy. CPU validation is serial. |
| Buffer pointers, repair state, snapshots, timing samples, output streams | Main/control thread | Single owner; swaps and host writes occur between dependent stages. |
| Browser frame cache and mesh arrays | JS callbacks and WebGL | JS event-loop ownership; bounded decode tasks publish completed frames, then rendering uploads buffers. |

These ownership rules explain our concurrency design; we still need the final sanitizer runs to test it.

**Decisions that mattered:**

| Decision | Alternative | Reason and evidence |
|---|---|---|
| D3Q19, direction-major storage, pull streaming | Proposed D3Q27; competing push writes | Fewer populations and explicit write ownership. Layout supports adjacent-site access; we did not retain an isolated layout benchmark. |
| Device-resident state with selected snapshots | Full lattice readback every step | Limits full transfers to save points. Even at one snapshot per 80 steps, snapshot work occupies 59.6% of the Vista CUDA run. |
| Binary VTI/PVD and offline WebGL replay | Large CSV series and remote interactive graphics | Separates simulation from viewing; compression, mask reuse, and surface-only exports reduce replay data. We did not measure the renderer changes separately. |

**Changes since the design.** We proposed a configurable 3D channel with a selectable inlet velocity and simple solid obstacles. Our channel implementation instead uses a stationary sphere, body forcing, and periodic or closed x boundaries; it does not provide the proposed inlet-velocity control. We kept the planned lattice Boltzmann approach, CPU/GPU implementations, generated inputs, and visualization. The later checkpoint proposed D3Q27, but we settled on D3Q19. We also added moving free surfaces, spray handling, slosh/collision/waterfall scenes, and an offline browser viewer. These additions let us show moving water as well as a filled channel. We ran our final matched timing study on Vista GH200 rather than the proposed Lonestar6 A100 platform; an earlier channel log records an A100 run. Our proposal listed CUDA 12.x as available, but that does not establish the CUDA version used for our final timings. We delivered 3D scenes rather than switching to our fixed-size 2D fallback, although physical-reference validation and systematic profiling remain incomplete.

## 3. Correctness

**Proposal acceptance checks.** Our periodic-channel log, `results/channel64_periodic_3600379_20261120T235757Z.log`, records one 64³ A100-PCIE-40GB run through 12,000 steps with 61 snapshots and a final “checks passed” message. Its largest logged relative mass error is `6.66604712519922e-13`, below our proposal's 0.5% limit (`0.005` as a fraction). This supports stable execution and mass conservation for this channel case; it does not establish an analytical flow solution or stability for every scene. We have not retained a matched CPU result for this channel run. Our proposal also committed to a moving-wall reference comparison by October 30, but we have no completed comparison to report.

**Reference and tolerance.** The serial application shares `model.hpp`, `scene.hpp`, `config.hpp`, and `output.hpp` with CUDA, which removes some implementation differences but is not an independent physical reference. Host fixtures separately check lattice moments, streaming, topology, and output framing. `src_surface_cpu/tests/check_output.py` requires exact cell types and solid masks, absolute field error at most `1e-10`, and relative total water-mass error below `1e-9`. Floating-point evaluation can differ across CPU/GPU builds, so approximate field comparisons are appropriate; classification disagreement is not excused by this tolerance. We use this tolerance for regression testing; it is not a physical accuracy bound or a grid-convergence result. Our proposal did not define the norm, fields, sampling times, or treatment of near-zero values for “within 1%.” An absolute `1e-10` check and exact classification check do not by themselves define that relative agreement metric. We need to specify it and report the result on identical CPU/GPU inputs before marking that condition met.

`src_surface_cpu/validation.md` records one local macOS serial run, system C++17 compiler with `-O3`, of the full slosh input: all 201 snapshots passed, maximum saved relative mass error was `1.522e-14`, and maximum saved Mach number was `0.06421`. The CPU model/compiler version were not retained. Its small shared-stage fixture matched every population, mass, and type for 300 steps. A separate 32³, 5,000-step CPU run at tau 0.8 and gravity −5e−5 passed guards but differed from historical CUDA output in **32 classifications at step 1,000 and 92 at step 5,000**. The historical GPU machine/build provenance is insufficient for diagnosing that mismatch.

Our project handoff separately reports a small host-harness/CUDA comparison below `9e-14` maximum field error with exact types and masks across six saved states. That is narrower evidence than a current full-application comparison. Neither it nor visually plausible animations establishes physical validation of the final scenes.

**Tests and CI.** Run `make -C src_surface host-check`, `make -C src_surface_cpu shared-check`, and `make -C src_3D host-check` for CPU-accessible fixtures. `make -C src_surface_cpu check` runs the larger CPU regression suite; we stopped its earlier execution during waterfall cases and cannot report a complete pass. On CUDA hardware, run `make -C src_surface check CUDA_ARCH=sm_90` and the corresponding `src_3D` check. Output checks cover PVD references, binary framing, finite fields, liquid fractions, masks, and mass. We have no checked-in CI workflow or saved evidence of automatic per-PR execution. Appendix B records report-preparation checks separately.

**Concurrency checks:**

| Tool | Machine / build | Input | Recorded result |
|---|---|---|---|
| ThreadSanitizer | Final CPU/OpenMP build: no saved machine/build record | Final slosh | No retained run; concurrency validation remains incomplete. |
| Compute Sanitizer memcheck | Vista NVIDIA GH200 120GB, `sm_90`; compiler version not retained | Historical D2Q9 2 × 2 initialization, collision, streaming, and 1,000-step rest | `work_done.md`, §7 reports zero errors in all four modes; repetition count not recorded. Does not cover final D3Q19 solver. |
| Compute Sanitizer memcheck | Final CUDA build | Final free-surface cases | Target exists, but no retained completed result. |
| Compute Sanitizer racecheck | Final CUDA build | Shared-memory hazards | No explicit `__shared__` arrays found in the final kernels; no racecheck log retained. Global-memory safety still needs review and testing. |

**Known defects and limitations.** We have not resolved the current CPU/GPU full-driver comparison. The long waterfall stopped on mass conservation after its last accepted step 172,000; its 712-frame replay is a partial run, not completion of the planned eight simulated seconds. The standard bulk Mach guard is 0.10; narrowly defined spray exceptions allow selected detached cells below 0.18, and repairs are specialized numerical interventions. There is no resolved-air dynamics or surface tension in these scenes, no laboratory validation, and no documented refinement study. Experimental spray-cluster and topology options must not silently change benchmark physics. Some of our READMEs and slides are stale: the checked-in final model is D3Q19, and the latest demo handoff removes the visual gate introduction.

## 4. Performance

### 4.1 Method

All Vista results below refer to workload **V**: slosh, 64 × 32 × 32 sites, 16,000 steps, snapshot every 80 steps including zero (201 snapshots), one run per configuration. This definition also applies to Appendix A.

| Item | Value / provenance |
|---|---|
| Machine and node | TACC Vista GH200, one Hopper GPU and 72-core Arm Grace CPU, as identified in final presentation slide 12. Exact node/job ID absent. |
| Build | Repository release defaults: CPU C++17 `-O3 -Wall -Wextra`; OpenMP adds `-fopenmp`; CUDA C++17 `-O2 -lineinfo -arch=sm_90`. Exact Vista compiler/CUDA versions and benchmark build transcript absent; these are reproducible defaults, not verified historical flags. |
| Physics | BGK, tau `0.534369317712`, gravity −2e−5, fill height 24, side gap 2, free-slip walls, atmospheric wall-gas reconstruction, droplet transport and the standard slosh repair flags. |
| Repetitions / statistic | One completed run per configuration; total wall time and within-run mean timestep/snapshot durations. No run-to-run uncertainty estimate. |
| Timer | `steady_clock`; timestep includes updates, validation, waits, and repairs; snapshot includes readback, field extraction, diagnostics, and file writes. Total includes setup/cleanup; excludes timing-log export, HTML generation, and browser rendering. |
| Placement | OpenMP static scheduling and requested team size; dynamic team sizing disabled. Historical affinity, pinning, and NUMA policy not recorded. |
| Data provenance | Presentation aggregate CSV preserves all backends. Nine OpenMP raw runs are present and agree with it. Vista `benchmarks/cpu/` and `benchmarks/cuda/` originals are absent from this checkout. |

### 4.2 Baselines

The serial baseline runs the same shared numerical stages, validations, and output rather than a debug-only or different-physics model. It is compiled with optimization by default, but retains host copies and serial stage organization, so it is not a highly tuned CPU LBM library. The OpenMP version parallelizes grid passes; the CUDA version launches them on the GPU. The one-thread OpenMP run is 633.200 s, versus 668.700 s for the separate serial build. With one run and incomplete build records, we cannot attribute this difference to a particular optimization.

### 4.3 Results

| Backend, workload V on Vista GH200, one run each | Total (s) | Mean timestep (ms) | Mean snapshot (ms) | Total speedup over serial |
|---|---:|---:|---:|---:|
| Serial CPU | 668.700 | 41.565 | 17.965 | 1.00× |
| OpenMP, 72 threads | 119.322 | 7.116 | 26.873 | 5.60× |
| CUDA | 5.128 | 0.105 | 15.193 | 130.41× |

Source: `presentation/final_presentation/results/slosh_timings.csv`; raw OpenMP confirmation in `benchmarks/cpu_threaded_runs/`. Appendix A contains the full scaling series and separate laptop measurements.

![CPU scaling with ideal line](figures/cpu_scaling.png)

**Figure 1.** Vista GH200 Grace CPU, workload V, one run per thread count. Speedup uses the **one-thread OpenMP** runtime so that the ideal line and measured series have the same baseline. Scaling reaches 5.31× at 72 threads and remains far below the ideal 72×.

![Available runtime versus problem size measurements](figures/problem_size.png)

**Figure 2.** Vista GH200, workload V, one run for each backend shown. Only **one input size** has a matched timing comparison; isolated markers deliberately avoid suggesting a measured size trend. We have no retained matched size sweep or GPU crossover search; larger demonstration grids are not equivalent benchmark points.

![CUDA aggregate timing phases](figures/phases.png)

**Figure 3.** Vista GH200 CUDA, workload V, one run. Snapshot work exceeds the entire timestep aggregate. These are the available measured phases, not a kernel/copy/CPU/wait decomposition: **1.684 s timesteps, 3.054 s snapshots, 0.390 s residual**. No explicit pipeline overlap is implemented; hardware-level overlap was not measured.

### 4.4 Analysis

**CPU scaling.** Increasing OpenMP from 48 to 72 threads reduces total time from 125.963 s to 119.322 s, a 5.27% decrease for 50% more threads. Using the one-thread OpenMP baseline, Amdahl's effective serial fraction is

`f = (1/S72 − 1/72) / (1 − 1/72) = 0.177`, with `S72 = 633.200 / 119.322 = 5.307`.

This 17.7% is an effective non-scaling fraction incorporating overhead and possible resource limits, not a measured serial-code percentage. Serial droplet processing, validation, snapshots, and repeated parallel-region barriers are visible in the source. We did not retain `perf`, bandwidth, affinity, or load-imbalance measurements to isolate their contributions, so bandwidth saturation, false sharing, and NUMA contention remain hypotheses rather than findings.

**GPU execution.** The mean timestep corresponds to **622.7 million lattice-site updates/s**, computed as 65,536 sites divided by 0.105240 ms on workload V. This includes validation and counts gas/solid sites even where collision skips work. It is not a kernel-only rate, achieved bandwidth, or floating-point throughput. Direction-major arrays support coalesced accesses; type-dependent branches and multiple full-grid passes create potential divergence and memory traffic. We have no Nsight Compute counters to establish occupancy, achieved/peak bandwidth, or whether these kernels are memory- or compute-bound.

**End to end.** The timestep aggregate is 32.8% of total CUDA time; useful GPU execution is only a subset because the timer includes launches, checks, and synchronization. Kernel utilization is therefore unknown. If timestep work alone became free while other phases stayed fixed, total speedup would be at most **1.49×**. Reaching another 2× requires reducing snapshot/host overhead as well. If the timestep and residual stayed unchanged, snapshot time would have to fall from 3.054 s to about **0.490 s**, a **6.23×** reduction. These are arithmetic bounds from one run, not demonstrated optimizations. GPU field extraction, reduced diagnostic output, or overlapped writing are candidates to measure while preserving benchmark output requirements.

### 4.5 One optimization, start to finish

Our strongest saved before/after comparison is moving the shared lattice passes from the serial application to CUDA. The symptom was a **665.042 s** timestep aggregate out of **668.700 s** on workload V. The change uses per-site GPU threads, direction-major persistent buffers, pull streaming, and pointer swaps (`src_surface/main.cu:612`; `src_surface/include/model.hpp`). The CUDA timestep aggregate is **1.684 s**, and total time becomes **5.128 s**. Measured phase totals show that snapshots become the largest aggregate afterward.

This is a comparison of complete execution backends, **not an isolated optimization experiment**. It does not establish the separate benefit of layout, block size, or pointer swaps, and its numerical-equivalence caveat still applies. We did not save a before/after Nsight trace or isolate a single change. Our next experiment would keep the fields and output cadence fixed, change only snapshot extraction/transfer organization, and measure CPU, copy, kernel, wait, and I/O times separately.

## 5. Against the proposal

**Success criterion.** Our proposal stated: “We will consider the project successful if the simulator produces stable three-dimensional flow through a channel and around at least one solid obstacle, preserves total simulated mass within 0.5%, and produces CPU and GPU results that agree within 1% for the same test case.” Our overall result is **partly met**. The proposal's bar was stability, mass conservation, and CPU/GPU agreement; the 130.41× Vista timing ratio is an additional result, not the original acceptance criterion.

| Proposal condition | Result | Evidence and remaining work |
|---|---|---|
| Stable 3D channel flow around at least one solid obstacle | Met for the recorded channel case | Our 64³ periodic channel with a stationary sphere completed 12,000 steps on an A100-PCIE-40GB, one saved run, with checks passing. We have not established analytical accuracy or arbitrary-input stability. |
| Total simulated mass preserved within 0.5% | Met for the recorded channel case | Maximum logged relative mass error was `6.666e−13` (`6.666e−11%`) in that run, compared with the proposal limit of `0.005` as a fraction. The compiler version and exact build command are missing from the log. |
| CPU and GPU results agree within 1% on the same case | Not yet demonstrated | We need a defined relative-error metric and a current matched comparison. Our historical classification mismatch does not by itself prove that the 1% condition failed, but it prevents us from claiming equivalence from the existing regression checks. |

**Risks.** The first three rows below copy our original proposal's risk descriptions. We add what happened and how we responded.

| Risk (from the proposal) | Did it happen? | What we noticed, and what we did |
|---|---|---|
| The simulation may produce fluid motion that looks reasonable but is numerically incorrect or becomes unstable after many steps. | Yes | Our long waterfall stopped on the mass-conservation guard, and a historical CPU/GPU comparison found different cell classifications. We used rest/streaming/conservation tests, low-Mach guards, and conservative interface repairs, and limited our claims to accepted recordings. We still owe the proposed moving-wall reference comparison and current CPU/GPU agreement test. |
| GPU performance may be limited by memory access, kernel-launch overhead, or unnecessary transfers between the CPU and GPU | Partly | Snapshot handling takes 59.6% of our Vista CUDA slosh time. We kept the grid on the device and used direction-major storage, but did not retain the separate transfer/kernel profile or achieved-bandwidth comparison promised for October 30. We cannot isolate launch, memory, or transfer costs from the current aggregate timers. |
| A teammate is unavailable (illness, drop, November interviews) | Not established from our records | We planned two standups per week, a check after seven days without commits, reassignment, and dropping performance benchmarking and visualization if needed. Our records do not establish whether an absence occurred or this fallback was used; commit inactivity alone is not evidence of unavailability. |
| Unanticipated: output and replay size grew with the 3D scenes | Yes | We switched from CSV visualization to binary VTI, compressed HTML, shared solid masks, and surface-only exports. Snapshot processing still dominates the measured CUDA runtime. |
| Unanticipated: remote graphics access was inconvenient | Yes | We saved fields on the compute machine and viewed them locally in self-contained HTML, avoiding dependence on X-forwarding. |

**Scope and schedule.** We planned shared interfaces and a serial prototype by October 10, matching CPU/GPU results on 64³ by October 30, validated 128³ and 256³ runs plus profiling and a measured GPU optimization by November 20, and our final demo/presentation by December 1 or 3. Our checkpoint notes show that we were still working on the 2D foundation in November, so we missed the original CPU/GPU integration schedule. Our final artifacts include 3D scenes and performance graphs, but they do not establish completion of the planned 128³/256³ validation milestone or isolated GPU optimization. The 256 × 128 × 128 waterfall is not a validated 256³ run. Appendix A records the measured workload; we have not treated the proposal's requested allocation of about 40 node-hours or 50 GB scratch as actual usage.

We added the 3D and free-surface implementations in `7c8eaa3` and `a27fee9`, followed by conservative cleanup and offline demos. We replaced the earlier D3Q27 `cpu_baseline/` from `a8ae6dc` with the matched D3Q19 application in `58a502a`; its older CPU size sweeps use a different workload. We did not activate the proposed fixed-grid 2D fallback. We left selectable inlet velocity, the moving-wall reference test, full matched size scaling, and the controlled profiling study unfinished. We still need to record when we made the individual scope decisions and whether responsibilities changed because of availability.

## 6. Team and process

### 6.1 Who owned what

We assigned primary ownership in our September proposal, then worked across components during integration. The table separates those assignments from work recorded in our commits. A commit identifies who submitted a change, so it may not capture pairing or work submitted by another member.

| Team member | Proposal ownership | Completed work in our records |
|---|---|---|
| Harish Eakambaram (he3837) | CPU implementations and reference correctness | 2D/3D integration, channel and surface additions, current CPU/OpenMP and benchmark integration, final slides: `7c8eaa3`, `173420f`, `a27fee9`, `58a502a`, `74305e0`. |
| Esteban Martinez (ecm3338) | GPU implementation, profiling, and optimizations | Disturbance and simulation recordings, surface-model support, RTX 3050 laptop benchmark: `a1af3cd`, `2a4072c`, `763ba98`, `ee7acf1`, `228308d`. Final profiler results remain missing. |
| Ibraheem Moin (im22439; Git alias `ibiwibby`) | Simulation controller, configuration, and CPU/GPU integration | Channel preset, offline renderer, interface cleanup, earlier CPU baseline, demo replays, RTX 3060 Ti handoff: `6a42d05`, `463f62a`, `9dda3d2`, `a8ae6dc`, `84a7079`, `8fa9755`. |
| Akshat Mehta (anm5453) | Benchmarking and visualization tools; final performance study | This was Akshat's assigned responsibility. We still need to add his specific completed contributions and supporting files or records; our current Git history has no commits under his name. |

### 6.2 How you worked

Our proposal called for jointly defining inputs/outputs, reviewing pull requests, debugging integration, verifying results, and preparing the report and presentation. We also planned for everyone to contribute to testing, documentation, review, and performance analysis. These were our commitments; our saved records do not establish that each activity happened as planned.

Our source revision contains **30 reachable commits, including two merge commits**: Harish authored 11, Ibraheem 12 across two aliases, and Esteban 7. These counts do not measure effort or capture work submitted by someone else. We have not included PR reviews, issue/milestone records, or a CI workflow in the repository, so we cannot report verified PR counts, reviewers, or automated checks. We need to add our actual meeting and review practices rather than describe the proposal's two weekly standups as completed meetings.

Appendix C lists the work we can currently connect to the four course roles. Our proposal supplies primary ownership, but it does not fill the gaps in completed role contributions, especially work done outside Git.

We finished integrated demos and handoff documents, but did not preserve all the evidence needed to reproduce our claims: our Vista baseline raw logs are missing, full-driver agreement is still open, and we did not consistently update README warnings when we added benchmarks. We also distinguish whole-run time divided by steps from actual timestep timings; our report uses `mean_step_ms` for the latter.

### 6.3 Retrospective

Sharing numerical headers and building small host tests helped us grow the initial CUDA demonstration into several 3D scenes. Separating simulation output from rendering let us improve the viewer without rerunning every experiment. Our guards also made failures visible: when the waterfall stopped, we could identify the last accepted frame instead of presenting the recording as a completed run.

We spent too much of the final integration period on presentation-ready scenes before finishing validation and profiling. A plausible animation, conserved mass, and a fast run answer different questions. We still needed a current CPU/GPU field comparison, the moving-wall reference test promised in our proposal, and a profiler trace. Porting repair logic into separate drivers also left us with code that had to be kept in sync even though the numerical headers were shared.

Next time, we would freeze one reference scene and its error metric before adding complex geometry. We would save the source revision, compiler versions, machine/job identity, affinity, commands, raw logs, and repeated timings with every benchmark. We would share more driver control logic and require a passing current CPU/GPU comparison before accepting a release. We would also reserve the final integration period for sanitizers, a small size sweep, profiling, and a fresh-clone reproduction rather than adding another scene.

## 7. Reproducing your results

Use https://github.com/ibiwibby/3D-Fluidsim at source revision `228308df585c26f05787a9a614f5ebca1692f697`. We still need to commit the report files, tag the submitted revision, and verify these instructions from a fresh clone on the target machine.

**Rebuild the report figures from saved data**, from the repository root, in an environment with Python and Matplotlib:

```sh
python 'final report/generate_figures.py'
```

This generates Figures 1–3 as PNG and SVG under `final report/figures/`, checking all OpenMP totals against their raw summaries. The Section 4 table and Appendix A come directly from `presentation/final_presentation/results/slosh_timings.csv`. The older presentation plotting script requires the missing Vista baseline `summary.csv` files and cannot regenerate its aggregate from this checkout alone.

**Build and rerun workload V on Vista.** The documented allocation recipe is `idev -p gh-dev -N 1 -n 1 -t 01:00:00`, followed by `module load gcc cuda` on the allocated node (`src_3D/tacc/README.md`). Supply your authorized project allocation if TACC requests it; no allocation ID or final slosh batch script is preserved. Record `module list`, compiler versions, GPU identity, and job/node details before measurement. From the repository root:

```sh
make -C src_surface_cpu CXX=g++
make -C src_surface_cpu threaded CXX=g++
make -C src_surface CUDA_ARCH=sm_90
make -C src_surface_cpu run OUTPUT=../results/report_cpu BENCHMARK_DIR=../benchmarks/report_serial
make -C src_surface_cpu run-threaded CXX=g++ THREADS=72 THREADED_OUTPUT=../results/report_cpu72 BENCHMARK_DIR=../benchmarks/report_omp72
make -C src_surface demo-slosh CUDA_ARCH=sm_90 SLOSH_OUTPUT=../results/report_cuda BENCHMARK_DIR=../benchmarks/report_gpu
python3 src_surface_cpu/tests/check_output.py results/report_cpu --reference results/report_cuda
python3 src_surface_cpu/tests/check_output.py results/report_cpu72 --reference results/report_cuda
```

These runs must use new, empty recording directories. Repeat OpenMP with 1, 2, 4, 8, 16, 24, 32, and 48 threads and distinct output/benchmark directories. Repeat entire configurations to estimate variability; the historical series has only one run each. Benchmark directories gain backend subdirectories (`cpu`, `cpu_threaded`, or `cuda`). A fresh field comparison may fail; investigate rather than weakening the acceptance threshold. New measurements do not automatically replace the historical presentation aggregate used by the report plotter.

Run the host/CUDA tests from Section 3 and `make -C src_surface memcheck CUDA_ARCH=sm_90` on the allocated GPU. A final OpenMP ThreadSanitizer run still needs a suitable compiler/runtime environment and retained log.

**Channel acceptance case.** On an allocated A100 node with the appropriate CUDA/compiler modules, the existing launcher can reproduce the recorded channel dimensions and duration using:

```sh
cd src_3D
CHANNEL64_STEPS=12000 CHANNEL64_OUTPUT_EVERY=200 CUDA_ARCH=sm_80 bash tacc/run64.sh periodic
```

The launcher selects a 64³ grid, radius-8 sphere, and body force `1.25e-6`. It writes a timestamped output directory and log. This reconstructs the case from our channel preset and saved log; we have not verified the exact historical compiler/build environment. Use `sm_90` for a new Vista run and label that result with its actual hardware rather than treating it as a repeat on the original A100. Return to the repository root for the commands below.

**Inputs and viewing.** Geometry is procedurally generated by `src_surface/include/scene.hpp`; no external fluid dataset is needed. The existing `results/` folders contain parameters, diagnostics, and available recordings. Full recording series and the long HTML may require separately fetching missing or Git LFS objects. Install the dependencies in `renderer/requirements.txt` in your chosen environment, then export:

```sh
python renderer/src/import_vtk.py results/report_cuda/flow.pvd 'final report/report_slosh.html' --fill-field liquid_fraction --step-seconds 0.00020192751093846088
```

Open the generated HTML locally. The time conversion is the documented slosh visualization scale, not measured runtime. `final demo/regenerate_html.sh` documents the multi-scene export; the golden long waterfall differs from the shorter top-level replay. Appendix D lists remaining submission requirements.

## References

1. Race Conditions. *3D Fluid Simulator Project Proposal — ECE 379K*. September 21, 2026. Team proposal; source of our acceptance criterion, ownership assignments, milestones, risk table, and requested resources.

2. Project source and evidence, revision `228308d`: `src_surface/`, `src_surface_cpu/`, `src_3D/`, `renderer/`, benchmark CSVs, and final/checkpoint PowerPoint decks. File/line references above refer to this revision.
3. Guo, Z., Zheng, C., and Shi, B. (2002). “Discrete lattice effects on the forcing term in the lattice Boltzmann method.” *Physical Review E*, 65, 046308. DOI: `10.1103/PhysRevE.65.046308`. Cited by `src_3D/README.md` for forcing.
4. M-Star CFD, “Theory and Implementation,” https://docs.mstarcfd.com/17_Theory/theory-and-implementation.html. D3Q19 background referenced by `src_3D/README.md`.
5. Three.js 0.160.1, bundled from the npm package's `build/three.min.js`; MIT license retained in `renderer/vendor/three.LICENSE`. This is the documented third-party renderer code dependency.
6. Checkpoint deck, “Prior Art” slide: Rinaldi et al., CUDA LBM (2012); Dan Schroeder's interactive LBM demonstration; ParaView visualization pipeline. These are documented influences; the repository does not supply complete bibliographic records or evidence of copied solver code. Complete attribution if adapted code is identified.

## Appendices

### Appendix A. Detailed measurements and provenance

Referenced by Sections 1 and 4. All rows in the following table are workload V on Vista GH200, one run each, with the build-provenance limitations in Section 4.1. Snapshot and timestep totals are distinct, and their sum can be below whole-run time because setup/cleanup are included only in the latter.

| Backend / threads | Total s | Mean timestep ms | Snapshot total s | End-to-end speedup vs serial |
|---|---:|---:|---:|---:|
| Serial | 668.700 | 41.565 | 3.611 | 1.00× |
| OpenMP 1 | 633.200 | 39.339 | 3.733 | 1.06× |
| OpenMP 2 | 497.024 | 30.852 | 3.351 | 1.35× |
| OpenMP 4 | 399.341 | 24.699 | 4.125 | 1.67× |
| OpenMP 8 | 258.085 | 15.911 | 3.483 | 2.59× |
| OpenMP 16 | 183.192 | 11.241 | 3.308 | 3.65× |
| OpenMP 24 | 156.884 | 9.579 | 3.593 | 4.26× |
| OpenMP 32 | 144.453 | 8.812 | 3.431 | 4.63× |
| OpenMP 48 | 125.963 | 7.629 | 3.859 | 5.31× |
| OpenMP 72 | 119.322 | 7.116 | 5.402 | 5.60× |
| CUDA | 5.128 | 0.105 | 3.054 | 130.41× |

The raw `timings.csv` files contain within-run timestep and snapshot samples, not independent benchmark repetitions. Median/p95 statistics in the aggregate describe those events. The saved Vista CUDA mean-timestep speedup over serial is 394.95×; versus 72-thread OpenMP it is 67.62×. Both retain the correctness caveat.

**Additional machines, same configured slosh workload, one run per saved summary:**

| Machine / source | Total s | Mean timestep ms | Snapshot total s | Build provenance |
|---|---:|---:|---:|---|
| RTX 3060 Ti 8 GiB, Windows; `benchmarks/ibra_3060ti_slosh/cuda/` | 10.204 | 0.463 | 2.388 | Handoff records commit `58a502a`, CUDA 13.2.78, MSVC x64, driver 610.88, `-arch=sm_86 -O2 -lineinfo`; host CPU model absent. |
| RTX 3050 laptop, identified by artifact directory `benchmarks/este_3050laptop_slosh/cuda/` | 14.185 | 0.769 | 1.478 | Exact GPU configuration, host CPU, compiler/CUDA version, power settings, and OS not retained with this result. |

These are separate system measurements, not controlled GPU-only comparisons. Their snapshot time depends on CPU/storage as well as device transfers. The 3050 `run.txt` records matching slosh settings and zero spray-exception/repair counters; this does not replace field comparison.

### Appendix B. Validation records

Referenced by Section 3. Historical evidence is in `work_done.md` §7, `src_surface_cpu/validation.md`, `src_surface_cpu/README.md`, and `benchmarks/ibra_3060ti_slosh/PROJECT_PROCESS.md`. We list earlier validation separately from the checks run while preparing this report.

The host checks run during report preparation used the local Intel Core i7-12700H WSL2 Linux environment, GCC 11.4.0, once per target, with each Makefile's flags. All three targets passed; a transcription of their result lines and build details is recorded in `host-checks.txt` alongside this report. These small host fixtures do not rerun the historical Vista performance measurements, validate the complete long-run solver, or establish GPU/CPU parity.

### Appendix C. Role evidence

Section 6.2 refers to these role records. We distinguish our proposal assignments from completed work. Where a contribution is missing, we need to add the specific task and evidence; a missing Git entry does not mean someone did no work.

**Harish Eakambaram (he3837)**

| Role | Specific evidence |
|---|---|
| Technical Lead / Architect | Added D3Q19 and free-surface integration: `7c8eaa3`, `a27fee9`. |
| Project Manager | Presentation preparation commits `3a3b0f7`, `74305e0` establish deliverable preparation; scheduling/review ownership not recorded. |
| Concurrency Specialist / Performance Engineer | `58a502a` contains OpenMP/benchmark integration and final performance artifacts. |
| Software Engineer / QA Lead | `work_done.md` attributes Vista checkpoint terminal results and animation acceptance to Harish; final full-driver QA sign-off absent. |

**Esteban Martinez (ecm3338)**

| Role | Specific evidence |
|---|---|
| Technical Lead / Architect | Simulation/surface support in `ee7acf1`; a distinct architecture decision is not documented. |
| Project Manager | We still need to record the scheduling or review work completed in this role. |
| Concurrency Specialist / Performance Engineer | RTX 3050 laptop timing artifacts added by `228308d`. |
| Software Engineer / QA Lead | Simulation and disturbance recordings: `a1af3cd`, `2a4072c`, `763ba98`; formal QA ownership not recorded. |

**Ibraheem Moin (im22439)**

| Role | Specific evidence |
|---|---|
| Technical Lead / Architect | Offline viewer/data pipeline `463f62a`; channel boundary preset `6a42d05`. |
| Project Manager | Presentation/demo handoff and reproducible lineup in `84a7079`; checkpoint deck `1e54f88`. |
| Concurrency Specialist / Performance Engineer | Earlier D3Q27 CPU baseline `a8ae6dc` (replaced before the final benchmark), GPU benchmark handoff `84a7079`, direction/buffer and interface work. |
| Software Engineer / QA Lead | Conservative interface cleanup `9dda3d2`; earlier baseline tests under `cpu_baseline/` at `a8ae6dc`. Harish introduced the current `src_surface_cpu/` in `58a502a`; we credit Ibraheem here for the earlier baseline. |

**Akshat Mehta (anm5453)**

| Role | Specific evidence |
|---|---|
| Technical Lead / Architect | We still need to record the completed contribution and its evidence. |
| Project Manager | We still need to record the completed contribution and its evidence. |
| Concurrency Specialist / Performance Engineer | Our proposal assigned Akshat the final performance study and, with Esteban, the November 20 profiling/optimization milestone. We still need his completed tasks and results. |
| Software Engineer / QA Lead | Our proposal assigned Akshat benchmarking and visualization tools, and committed everyone to testing and documentation. We still need his specific implementation/QA contributions. |

### Appendix D. Submission gaps

Section 7 refers to this list. We still need to document completed team contributions, actual meeting/review practices, scope-decision dates, and whether teammate unavailability affected our work. We need to recover Vista serial/CUDA raw logs and machine/build details, define and evaluate the proposal's 1% CPU/GPU comparison, and complete or explicitly leave unmet the moving-wall reference test. Final sanitizer runs, repeated timings, a matched size sweep, separate phase timings, profiler analysis, and an isolated optimization comparison remain outstanding. If we already have any of these results outside the repository, we need to add their logs and update the corresponding sections.

Before submission, we need to commit the report and figure generator, tag the submitted revision, and have a teammate follow Section 7 from a fresh clone on the target machine. We also need to export one PDF and check that the main report, figures, and references fit ten pages, excluding appendices. Any unresolved limitations will remain in the submitted report.
