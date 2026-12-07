#!/usr/bin/env bash
# Usage: bash 3dfluid-vista-cpu-suite.sh [source-root]
set -euo pipefail
root=$(cd -- "${1:-$PWD}" && pwd -P)
steps=${STEPS:-16000}
minutes=${BUDGET_MINUTES:-75}
compiler=${CXX:-/usr/bin/g++}
read -r -a counts <<< "${THREAD_COUNTS:-72 1 2 4 8 16 24 32 48}"
for value in "$steps" "$minutes" "${counts[@]}"; do
    [[ $value =~ ^[1-9][0-9]{0,7}$ ]] || { echo "Steps, thread counts, and budget must be positive integers." >&2; exit 2; }
done
[[ -n ${SLURM_JOB_ID:-} ]] || { echo "Run from an allocated Vista compute node." >&2; exit 2; }
[[ -f $root/src_surface_cpu/main.cpp ]] || { echo "Pass the directory containing src_surface_cpu/main.cpp." >&2; exit 2; }
for tool in "$compiler" nproc python3 timeout tar; do
    command -v "$tool" >/dev/null || { echo "Missing $tool." >&2; exit 2; }
done
cores=$(nproc)
scratch=${SCRATCH:?Set SCRATCH to your Vista scratch directory}
out=$(mktemp -d "$scratch/fluid-cpu-$SLURM_JOB_ID.XXXXXX")
mkdir "$out/build"
deadline=$((SECONDS + 60 * minutes))
if command -v squeue >/dev/null; then
    left=$(timeout 5 squeue -h -j "$SLURM_JOB_ID" -o '%L' 2>/dev/null | head -n 1 || true)
    remaining=$((60 * minutes + 60))
    if [[ $left =~ ^([0-9]+):([0-9][0-9]):([0-9][0-9])$ ]]; then
        remaining=$((3600 * 10#${BASH_REMATCH[1]} + 60 * 10#${BASH_REMATCH[2]} + 10#${BASH_REMATCH[3]}))
    elif [[ $left =~ ^([0-9]+):([0-9][0-9])$ ]]; then
        remaining=$((60 * 10#${BASH_REMATCH[1]} + 10#${BASH_REMATCH[2]}))
    fi
    if (( remaining - 60 < 60 * minutes )); then deadline=$((SECONDS + remaining - 60)); fi
fi
printf 'Results: %s (visible CPU cores: %s)\n' "$out" "$cores"
printf 'case\tthreads\texit_code\tstatus\n' > "$out/runs.tsv"
{
    date -u
    printf 'node=%s\njob=%s\npartition=%s\ncores_visible=%s\nsteps=%s\ncompiler=%s\n' \
        "$HOSTNAME" "$SLURM_JOB_ID" "${SLURM_JOB_PARTITION:-unknown}" "$cores" "$steps" "$compiler"
    git -C "$root" rev-parse HEAD 2>/dev/null || true
    "$compiler" --version
    sha256sum "$root"/src_surface_cpu/{main.cpp,serial_runtime.hpp} "$root"/src_surface/include/*.hpp
    command -v lscpu >/dev/null && lscpu || true
    command -v taskset >/dev/null && taskset -pc "$$" || true
    type module >/dev/null 2>&1 && module list || true
    env | grep -E '^(OMP_|GOMP_|SLURM_CPU)' || true
    df -h "$out"
} > "$out/environment.log" 2>&1

finish() {
    local rc=$?
    trap - EXIT
    python3 - "$out" <<'PY' || true
import csv
from pathlib import Path
import sys

root = Path(sys.argv[1])
rows = []
for case in csv.DictReader((root / "runs.tsv").open(), delimiter="\t"):
    if case["status"] != "ok":
        continue
    backend = "cpu" if case["case"] == "serial" else "cpu_threaded"
    path = root / case["case"] / "timings" / backend / "summary.csv"
    with path.open() as stream:
        measurement = next(csv.DictReader(stream))
    rows.append({"case": case["case"], **measurement})
if rows:
    with (root / "summary.csv").open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
PY
    if tar -czf "$out.tar.gz" --exclude='*.vti' --exclude='*/build' -C "$scratch" "${out##*/}"; then
        printf '\nCopy-back archive: %s.tar.gz\n' "$out"
    else
        printf '\nArchive failed. Logs: %s\n' "$out" >&2
        rc=1
    fi
    exit "$rc"
}
trap finish EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

build() {
    local name=$1
    shift
    local limit=$((deadline - SECONDS))
    if (( limit < 10 )); then echo "Allocation too short to build." >&2; return 1; fi
    local args=(-I"$root/src_surface/include" -std=c++17 -Wall -Wextra -O3 "$@"
                "$root/src_surface_cpu/main.cpp" -o "$out/build/$name")
    { printf '%q ' "$compiler" "${args[@]}"; printf '\n'; } >> "$out/build-commands.sh"
    timeout --kill-after=5s "$limit" "$compiler" "${args[@]}" >> "$out/build.log" 2>&1 ||
        { echo "Build failed; see $out/build.log" >&2; return 1; }
}

run_case() {
    local name=$1 threads=$2 backend=$3 binary=$4
    shift 4
    local limit=$((deadline - SECONDS)) rc=0 status=ok
    if (( threads > cores )); then
        printf '%s\t%s\t-\tcores_unavailable\n' "$name" "$threads" >> "$out/runs.tsv"
        printf 'Skipping %s: only %s CPU cores visible.\n' "$name" "$cores"
        return 1
    fi
    if (( limit < 10 )); then
        printf '%s\t%s\t-\tbudget_exhausted\n' "$name" "$threads" >> "$out/runs.tsv"
        return 1
    fi
    mkdir "$out/$name"
    local args=(--dam "$@" --steps "$steps" --output-every 80
                --output "$out/$name/frames" --benchmark-dir "$out/$name/timings")
    { printf '%q ' timeout --kill-after=5s "$limit" "$binary" "${args[@]}"; printf '\n'; } > "$out/$name/command.sh"
    printf 'Running %s with %s thread(s)\n' "$name" "$threads"
    timeout --kill-after=5s "$limit" "$binary" "${args[@]}" > "$out/$name/console.log" 2>&1 || rc=$?
    if (( rc != 0 )); then
        status=failed
        if (( rc == 124 || rc == 137 )); then status=timed_out_or_killed; fi
    else
        local summary=$out/$name/timings/$backend/summary.csv
        if [[ ! -s $summary || ! -s $out/$name/timings/$backend/timings.csv ]] ||
           ! awk -F, -v s="$steps" -v t="$threads" 'NR==2 {ok=($6==s && $7==s && $NF==t)} END {exit !ok}' "$summary"; then
            rc=1
            status=missing_or_incomplete_timings
        fi
    fi
    printf '%s\t%s\t%s\t%s\n' "$name" "$threads" "$rc" "$status" >> "$out/runs.tsv"
    if (( rc != 0 )); then printf '%s: %s. See %s/%s/console.log\n' "$name" "$status" "$out" "$name"; fi
    return "$rc"
}

build serial
build openmp -fopenmp
run_case serial 1 cpu "$out/build/serial" || true
for threads in "${counts[@]}"; do
    run_case "omp-$threads" "$threads" cpu_threaded "$out/build/openmp" --threads "$threads" || true
done
awk -F '\t' 'NR>1 && $4!="ok" {failed=1} END {exit failed}' "$out/runs.tsv"
