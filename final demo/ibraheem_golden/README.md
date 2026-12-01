# Final demo

Open the local HTML files directly in Edge or Chrome.

| Replay | File |
| --- | --- |
| Slosh with Liquid Surface, Speed, and Density views | [demo_slosh.html](demo_slosh.html) |
| Refined waterfall and pillar | [waterfall_refined_dense.html](waterfall_refined_dense.html) |
| Offset dam breaks | [demo_collision_offset.html](demo_collision_offset.html) |
| CPU dam-break replay | [dam_break_cpu.html](dam_break_cpu.html) |

Play from the beginning of either dam replay to see its gate lift. The lift is a visual introduction. The recorded solver steps start after it opens.

The HTMLs are self-contained. The 141 MB pillar replay uses Git LFS. To retrieve it in a local checkout, install Git LFS, then run `git lfs install` and `git lfs pull` from the repository root. You can also download the pillar file from its GitHub file page.

The [rebuild commands](../results/README.md) use the original VTI recordings. The slosh and offset collision exports use `--release-gate`.

## Regenerate from the Makefile outputs

After running the three `src_surface` demo targets and copying their complete
recordings into `results/`, run from inside `final demo/`:

```sh
cd "final demo"  # from the repository root
bash regenerate_html.sh
```

The script resolves inputs relative to the repository, so running it from this
folder uses these inputs and writes into `ibraheem_golden/`:

| Input | Output in this folder |
|---|---|
| `results/demo_slosh/flow.pvd` | `demo_slosh.html` |
| `results/demo_collision_offset/flow.pvd` | `demo_collision_offset.html` |
| `results/waterfall_refined_dense/flow.pvd` | `waterfall_refined_dense.html` |
| `results/dam_break_cpu/flow.pvd` | `dam_break_cpu.html` |

All VTI files referenced by each PVD must also be present. Successful exports
replace the corresponding HTML; a failed conversion preserves that HTML's
previous version. Use `--dry-run` to print the commands without reading recordings
or changing HTML (and without installing dependencies). To render only the CPU
comparison without rebuilding the existing demos, run from `final demo/`:

```sh
bash regenerate_html.sh --only dam_break_cpu
```

The Bash script creates/reuses `final demo/.venv` and runs `pip install -r
../renderer/requirements.txt` automatically inside it. No activation, sudo,
GUI, or X-forwarding is needed. It uses standard Bash and Linux-compatible tools.
Set `PYTHON=/path/to/python3` to choose the Python used to create the environment;
set `VENV_DIR=/absolute/path/to/venv` to change its location. The environment is
ignored by Git and should be created separately on each machine.

For TACC, make a Python 3 installation with `venv` and `pip` available first.
If the compute node cannot download packages, prepare the environment where
package downloads are available, using the same shared filesystem and compatible
Python environment:

```sh
# Inside final demo/: prepare packages only (no recordings required).
bash regenerate_html.sh --setup-only
# Later, on the node used for rendering:
bash regenerate_html.sh
```

Subsequent runs reuse the installed packages; pip does not request an upgrade.
HTML generation uses CPU and memory, not CUDA. Run the large waterfall export
within a suitable compute allocation, then copy the generated HTML to your
laptop to view it.

The 3D HTML exporter is `renderer/src/import_vtk.py`. The animation scripts in
`scripts/` accept 2D CSV data and produce GIF/PNG files, so they cannot regenerate
these 3D HTML replays. The Bash script uses the existing 3D exporter, original
physical-time conversions, and visual release gates for the two dam scenes,
including the CPU replay.
The fresh waterfall recording uses `flow.pvd`, not the historical stitched
`flow_full.pvd` described above.

The simulation requires an empty output directory. Existing recordings are not
deleted or renamed by this script or by the Makefile targets.


The CPU replay uses `results/dam_break_cpu/` with the same renderer,
liquid-fraction field, physical time conversion, and release-gate effect as the GPU
slosh replay. Open `dam_break_cpu.html` alongside `demo_slosh.html` for visual
comparison. The field-by-field CPU/GPU comparison is documented in
`../src_surface_cpu/validation.md`.
