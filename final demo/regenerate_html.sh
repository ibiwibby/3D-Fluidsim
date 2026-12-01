#!/usr/bin/env bash
# Rebuild offline 3D replays from the current src_surface Makefile outputs.
set -euo pipefail
DEMO_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd -- "$DEMO_DIR/.." && pwd)"
BOOTSTRAP_PYTHON="${PYTHON:-python3}"
VENV_DIR="${VENV_DIR:-$DEMO_DIR/.venv}"
HTML_DIR="$DEMO_DIR"

if [[ "${1:-}" == "--help" ]]; then
    echo "Usage (from final demo/): bash regenerate_html.sh [--dry-run|--setup-only|--only NAME]"
    echo "Creates/reuses .venv and installs renderer/requirements.txt automatically."
    echo "Reads the demo recordings in ../results/ and writes their HTML files beside this script."
    echo "--setup-only: prepare dependencies without reading recordings or rendering."
    echo "--dry-run: print commands without installing packages or writing files."
    echo "Optional: PYTHON=/path/to/python3 VENV_DIR=/absolute/path/to/venv"
    exit 0
fi
DRY_RUN=0
SETUP_ONLY=0
ONLY=""
if [[ $# -eq 1 && "$1" == "--dry-run" ]]; then
    DRY_RUN=1
elif [[ $# -eq 1 && "$1" == "--setup-only" ]]; then
    SETUP_ONLY=1
elif [[ $# -eq 2 && "$1" == "--only" ]]; then
    ONLY="$2"
elif [[ $# -ne 0 ]]; then
    echo "Unknown arguments. Use --help." >&2
    exit 2
fi

# Linux/POSIX virtualenv layout; do not modify the cluster's system Python.
PYTHON="$VENV_DIR/bin/python"
if [[ "$DRY_RUN" -eq 1 ]]; then
    printf '%q ' "$BOOTSTRAP_PYTHON" -m venv "$VENV_DIR"; printf '\n'
    printf '%q ' "$PYTHON" -m pip install --disable-pip-version-check -r "$REPO_DIR/renderer/requirements.txt"; printf '\n'
else
    if [[ ! -x "$PYTHON" ]]; then
        command -v "$BOOTSTRAP_PYTHON" >/dev/null || {
            echo "Python not found: $BOOTSTRAP_PYTHON. Load a Python 3 module or set PYTHON." >&2
            exit 1
        }
        "$BOOTSTRAP_PYTHON" -m venv "$VENV_DIR" || {
            echo "Could not create $VENV_DIR. Use a Python installation with venv/pip support." >&2
            exit 1
        }
    fi
    "$PYTHON" -m pip install --disable-pip-version-check -r "$REPO_DIR/renderer/requirements.txt" || {
        echo "Dependency setup failed. On TACC, run --setup-only where package downloads are available, then reuse this environment." >&2
        exit 1
    }
    if [[ "$SETUP_ONLY" -eq 1 ]]; then
        echo "Renderer environment ready: $VENV_DIR"
        exit 0
    fi
fi

recordings=(demo_slosh demo_collision_offset waterfall_refined_dense dam_break_cpu)
seconds=(0.00020192751093846088 0.00014206859694715124 4.2236169164933126e-05 0.00020192751093846088)
if [[ -n "$ONLY" ]]; then
    found=0
    for recording in "${recordings[@]}"; do [[ "$recording" == "$ONLY" ]] && found=1; done
    [[ "$found" -eq 1 ]] || { echo "Unknown recording: $ONLY" >&2; exit 2; }
    recordings=("$ONLY")
    case "$ONLY" in
        demo_slosh) seconds=(0.00020192751093846088) ;;
        demo_collision_offset) seconds=(0.00014206859694715124) ;;
        waterfall_refined_dense) seconds=(4.2236169164933126e-05) ;;
        dam_break_cpu) seconds=(0.00020192751093846088) ;;
    esac
fi
# Check all inputs before replacing any HTML. The importer validates referenced VTI files.
if [[ "$DRY_RUN" -eq 0 ]]; then
    for recording in "${recordings[@]}"; do
        if [[ ! -f "$REPO_DIR/results/$recording/flow.pvd" ]]; then
            echo "Missing recording: $REPO_DIR/results/$recording/flow.pvd" >&2
            echo "Run the corresponding src_surface demo target and copy all VTI files first." >&2
            exit 1
        fi
    done
fi

# Write to a temporary HTML first so a failed conversion preserves the existing replay.
TEMP_HTML=""
trap 'if [[ -n "$TEMP_HTML" ]]; then rm -f -- "$TEMP_HTML"; fi' EXIT
for i in "${!recordings[@]}"; do
    recording="${recordings[$i]}"
    destination="$HTML_DIR/$recording.html"
    args=("$REPO_DIR/results/$recording/flow.pvd" "$destination"
          --fill-field liquid_fraction --step-seconds "${seconds[$i]}")
    if [[ "$recording" != waterfall_refined_dense ]]; then
        args+=(--release-gate)
    fi
    if [[ "$DRY_RUN" -eq 1 ]]; then
        printf '%q ' "$PYTHON" "$REPO_DIR/renderer/src/import_vtk.py" "${args[@]}"
        printf '\n'
    else
        TEMP_HTML="$(mktemp "$HTML_DIR/.${recording}.XXXXXX")"
        args[1]="$TEMP_HTML"
        "$PYTHON" "$REPO_DIR/renderer/src/import_vtk.py" "${args[@]}"
        mv -f -- "$TEMP_HTML" "$destination"
        TEMP_HTML=""
        echo "Saved $destination"
    fi
done
