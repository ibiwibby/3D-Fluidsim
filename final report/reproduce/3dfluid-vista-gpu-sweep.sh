#!/usr/bin/env bash
# Usage: bash 3dfluid-vista-gpu-suite.sh [source-root]
set -euo pipefail
root=$(cd -- "${1:-$PWD}" && pwd -P)
steps=${STEPS:-16000}
falls=${WATERFALL_STEPS:-10400}
sweep=${SWEEP_STEPS:-1000}
sweep_only=${SWEEP_ONLY:-0}
repeats=${SWEEP_REPEATS:-3}
minutes=${BUDGET_MINUTES:-40}
profiles=${PROFILE:-1}
smoke=${SMOKE_ONLY:-0}
compiler=${HOST_CXX:-/usr/bin/g++}

for v in "$steps" "$falls" "$sweep" "$repeats" "$minutes"; do
    [[ $v =~ ^[1-9][0-9]{0,7}$ ]] || { echo "Steps, repeats and budget must be positive integers." >&2; exit 2; }
done
for v in "$profiles" "$smoke" "$sweep_only" "${REGRESSION:-0}"; do
    [[ $v == 0 || $v == 1 ]] || { echo "PROFILE, SMOKE_ONLY, SWEEP_ONLY and REGRESSION must be 0 or 1." >&2; exit 2; }
done
[[ -n ${SLURM_JOB_ID:-} ]] || { echo "Run inside an allocated Vista GH200 job." >&2; exit 2; }
[[ -f $root/src_surface/main.cu ]] || { echo "Pass the directory containing src_surface/main.cu." >&2; exit 2; }
gpu=$(nvidia-smi --query-gpu=name --format=csv,noheader) ||
    { echo "GPU access failed. Run directly from the original idev shell." >&2; exit 2; }
[[ $gpu == *GH200* ]] || { printf 'Expected a GH200, found %s\n' "$gpu" >&2; exit 2; }
if ! command -v nvcc >/dev/null && type module >/dev/null 2>&1; then module load cuda; fi
for tool in nvcc python3 timeout tar "$compiler"; do
    command -v "$tool" >/dev/null || { echo "Missing $tool." >&2; exit 2; }
done

scratch=${SCRATCH:?Set SCRATCH to your Vista scratch directory}
out=$(mktemp -d "$scratch/fluid-gpu-$SLURM_JOB_ID.XXXXXX")
deadline=$((SECONDS + 60 * minutes))
if command -v squeue >/dev/null; then
    left=$(timeout 5 squeue -h -j "$SLURM_JOB_ID" -o '%L' 2>/dev/null | head -n 1 || true)
    remaining=$((60 * minutes + 45))
    if [[ $left =~ ^([0-9]+):([0-9][0-9]):([0-9][0-9])$ ]]; then
        remaining=$((3600 * 10#${BASH_REMATCH[1]} + 60 * 10#${BASH_REMATCH[2]} + 10#${BASH_REMATCH[3]}))
    elif [[ $left =~ ^([0-9]+):([0-9][0-9])$ ]]; then
        remaining=$((60 * 10#${BASH_REMATCH[1]} + 10#${BASH_REMATCH[2]}))
    fi
    if (( remaining - 45 < 60 * minutes )); then deadline=$((SECONDS + remaining - 45)); fi
fi

printf 'Results: %s\n' "$out"
printf 'case\tkind\trequested_steps\texit_code\tstatus\n' > "$out/runs.tsv"

finish() {
    local rc=$?
    trap - EXIT
    python3 - "$out" <<'PY' || true
import csv
from pathlib import Path
import sys

root = Path(sys.argv[1])
rows = []
with (root / "runs.tsv").open() as stream:
    for run in csv.DictReader(stream, delimiter="\t"):
        if run["kind"] != "benchmark" or run["status"] != "ok":
            continue
        case = run["case"]
        with (root / case / "timings/cuda/summary.csv").open() as summary:
            row = next(csv.DictReader(summary))
        rows.append({
            "case": case, "grid": "x".join(row[key] for key in ("nx", "ny", "nz")),
            "completed_steps": row["completed_steps"], "snapshots": row["snapshots"],
            "total_seconds": float(row["total_solver_ns"]) / 1e9,
            "median_step_ms": float(row["timestep_median_ns"]) / 1e6,
            "p95_step_ms": float(row["timestep_p95_ns"]) / 1e6,
            "snapshot_seconds": float(row["snapshot_total_ns"]) / 1e9,
            "million_sites_per_second": 1e3 / float(row["timestep_ns_per_site"]),
        })
if rows:
    with (root / "summary.csv").open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
PY
    if tar -czf "$out.tar.gz" --exclude='*.vti' --exclude='*/build' -C "$scratch" "${out##*/}"; then
        printf '\nLogs: %s\nCopy-back archive: %s.tar.gz\n' "$out" "$out"
    else
        echo "Archive failed. Logs are in $out." >&2
        rc=1
    fi
    exit "$rc"
}
trap finish EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

{
    date -u
    printf 'node=%s\njob=%s\nsource=%s\nhost_compiler=%s\n' "$HOSTNAME" "$SLURM_JOB_ID" "$root" "$compiler"
    git -C "$root" rev-parse HEAD 2>/dev/null || true
    sha256sum "$root/src_surface/main.cu" "$root"/src_surface/include/*.hpp
    nvidia-smi
    nvcc --version
    "$compiler" --version
    type module >/dev/null 2>&1 && module list || true
    df -h "$out"
} > "$out/environment.log" 2>&1

mkdir "$out/build"
cp "$root/src_surface/main.cu" "$out/build/"
cp -R "$root/src_surface/include" "$out/build/"
binary=$out/build/surface

# Only relax the timing option's CLI restriction in the private build copy.
python3 - "$out/build/main.cu" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
source = path.read_text()
old = "test||info||surface_only||checkpoint_step>=0||!resume.empty()||!Benchmark::is_slosh(c)"
if old in source:
    source = source.replace(old, "test||info||checkpoint_step>=0||!resume.empty()", 1)
    source = source.replace(
        "Benchmark logging requires a fresh, full-field 64x32x32 slosh run",
        "Benchmark logging requires a fresh simulation run", 1)
    path.write_text(source)
PY
diff -u "$root/src_surface/main.cu" "$out/build/main.cu" > "$out/timing-only.patch" || [[ $? == 1 ]]

run_logged() {
    local name=$1 kind=$2 requested=$3 limit=$4
    shift 4
    local available=$((deadline - SECONDS)) result=0 status=ok
    if (( available < 10 )); then
        printf '%s\t%s\t%s\t-\tbudget_exhausted\n' "$name" "$kind" "$requested" >> "$out/runs.tsv"
        return 1
    fi
    if (( limit == 0 || limit > available )); then limit=$available; fi
    mkdir "$out/$name"
    { printf '%q ' timeout --kill-after=5s "$limit" "$@"; printf '\n'; } > "$out/$name/command.sh"
    printf 'Running %s (up to %ss)\n' "$name" "$limit"
    timeout --kill-after=5s "$limit" "$@" > "$out/$name/console.log" 2>&1 || result=$?
    if (( result != 0 )); then
        status=failed
        if (( result == 124 || result == 137 )); then status=timed_out_or_killed; fi
    elif [[ $kind == benchmark ]]; then
        local timing=$out/$name/timings/cuda
        if [[ ! -s $timing/summary.csv || ! -s $timing/timings.csv ]] ||
           ! awk -F, -v steps="$requested" 'NR==2 {ok=($6==steps && $7==steps)} END {exit !ok}' "$timing/summary.csv"; then
            result=1
            status=missing_or_incomplete_timings
        fi
    fi
    printf '%s\t%s\t%s\t%s\t%s\n' "$name" "$kind" "$requested" "$result" "$status" >> "$out/runs.tsv"
    if (( result != 0 )); then printf '%s: %s (see %s/%s/console.log)\n' "$name" "$status" "$out" "$name"; fi
    return "$result"
}

benchmark() {
    local name=$1 requested=$2 cadence=$3
    shift 3
    run_logged "$name" benchmark "$requested" 0 "$binary" "$@" \
       --steps "$requested" --output-every "$cadence" --output "$out/$name/frames" \
       --benchmark-dir "$out/$name/timings"
}

common=(--slip-walls --reconstruct-wall-gas --move-droplets --repair-spray-fill
        --repair-connected-fill --merge-wall-spray --wall-spray-grace 512 --tau .534369317712)
dam=(--dam --gravity -2e-5 --allow-one-spray-cell "${common[@]}")
slosh=("${dam[@]}" --size 32 --length 64 --fill-height 24 --side-gap 2)
collision=(--collision --collision-offset 7 --size 56 --length 112 --height 60
           --fill-height 24 --side-gap 13 --gravity -1.65e-5
           --allow-one-spray-cell --surface-only "${common[@]}")
waterfall=(--waterfall --pillar --pillar-gap 49 --size 128 --length 256
           --ledge-length 68 --ledge-drop 4 --fill-height 48 --side-gap 6 --gravity -3.5e-6
           --allow-spray-clusters --surface-only "${common[@]}")

run_logged compile build 0 180 nvcc -std=c++17 -arch=sm_90 -O2 -lineinfo \
    -ccbin "$compiler" -I"$out/build/include" "$out/build/main.cu" -o "$binary"
benchmark smoke 20 20 "${dam[@]}" --size 16 --length 32 --fill-height 12 --side-gap 1 --surface-only
if (( smoke )); then exit 0; fi

if (( ! sweep_only )); then
    benchmark slosh "$steps" 80 "${slosh[@]}" || true
    benchmark offset-collision "$steps" 60 "${collision[@]}" || true
    benchmark waterfall-pilot 200 200 "${waterfall[@]}" || true
fi

for ((rep=1; rep<=repeats; rep++)); do
    for width in 16 32 64 96 128; do
        length=$((2 * width))
        benchmark "sweep-${length}x${width}x${width}-$rep" "$sweep" 200 "${dam[@]}" \
            --size "$width" --length "$length" --fill-height "$((3 * width / 4))" \
            --side-gap "$((width / 16))" --surface-only || true
    done
done

if (( profiles && ! sweep_only )); then
    for scene in slosh collision waterfall; do
        case "$scene" in
            slosh) args=("${slosh[@]}"); cadence=80 ;;
            collision) args=("${collision[@]}"); cadence=60 ;;
            waterfall) args=("${waterfall[@]}"); cadence=200 ;;
        esac
        if command -v nsys >/dev/null; then
            name=nsys-$scene
            run_logged "$name" profiler 200 60 nsys profile --trace=cuda,nvtx,osrt \
                --sample=none --cpuctxsw=none --stats=true --output="$out/$name/trace" \
                "$binary" "${args[@]}" --steps 200 --output-every "$cadence" --output "$out/$name/frames" || true
        fi
        if command -v ncu >/dev/null; then
            name=ncu-$scene
            run_logged "$name" profiler 20 60 ncu --kernel-name 'regex:k_(collide|transport)' \
                --launch-count 2 --set basic --export "$out/$name/kernels" \
                "$binary" "${args[@]}" --steps 20 --output-every 20 --output "$out/$name/frames" || true
        fi
    done
    for tool in nsys ncu; do
        if ! command -v "$tool" >/dev/null; then
            printf '%s\tprofiler\t-\t-\ttool_unavailable\n' "$tool" >> "$out/runs.tsv"
        fi
    done
fi

if (( ! sweep_only && falls > 200 )); then benchmark waterfall-pillar "$falls" 200 "${waterfall[@]}" || true; fi
if (( ${REGRESSION:-0} )); then run_logged regression gpu_check 0 300 "$binary" --check || true; fi

# Profiler restrictions are recorded separately from unprofiled benchmark failures.
awk -F '\t' '$2=="benchmark" && $5!="ok" {failed=1} END {exit failed}' "$out/runs.tsv"
