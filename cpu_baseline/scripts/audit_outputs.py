"""Cross-check exported full volumes, slices, diagnostics, and rendered frames."""
import csv
from pathlib import Path
import numpy as np
from PIL import Image

root = Path(__file__).resolve().parents[1]
folder = root / "results" / "demo"
with (folder / "diagnostics.csv").open() as f:
    diagnostics = list(csv.DictReader(f))
with (folder / "slices.csv").open() as f:
    slices = list(csv.DictReader(f))
volumes = {}
for record in diagnostics:
    step = int(record["step"])
    lines = (folder / f"flow_{step:06d}.vtk").read_text().splitlines()
    dims = tuple(map(int, next(l for l in lines if l.startswith("DIMENSIONS ")).split()[1:]))
    nx, ny, nz = dims
    scalar = lines.index("LOOKUP_TABLE default") + 1
    vector = lines.index("VECTORS velocity double")
    rho = np.fromstring(" ".join(lines[scalar:vector]), sep=" ")
    u = np.fromstring(" ".join(lines[vector+1:]), sep=" ").reshape(-1, 3)
    assert len(rho) == len(u) == nx*ny*nz
    assert np.isfinite(rho).all() and np.isfinite(u).all() and (rho>0).all()
    assert abs(rho.sum()/float(record["mass"])-1) < 1e-12
    energy = .5*np.mean(rho*np.sum(u*u, axis=1))
    assert abs(energy/float(record["mean_kinetic_energy"])-1) < 1e-12
    volumes[step] = np.column_stack((rho, u)).reshape(nz, ny, nx, 4)
for record in slices:
    step, plane, a, b = (int(record[k]) for k in ("step", "plane", "a", "b"))
    volume = volumes[step]
    nz, ny, nx, _ = volume.shape
    expected = (volume[nz//2,b,a] if plane==0 else
                volume[b,ny//2,a] if plane==1 else volume[b,a,nx//2])
    actual = np.array([float(record[k]) for k in ("rho", "ux", "uy", "uz")])
    assert np.array_equal(expected, actual)
with Image.open(folder / "vortex.gif") as gif:
    assert gif.n_frames == len(diagnostics)
    size = gif.size
for name in ("initial.png", "final.png", "volume.png", "energy.png"):
    with Image.open(folder / name) as im:
        im.verify()
print(f"PASS {len(volumes)} complete VTK volumes: finite fields, positive density, mass and kinetic energy match diagnostics")
print(f"PASS {len(slices)} slice records exactly match corresponding full-volume cells")
print(f"PASS GIF has {len(diagnostics)} frames at {size}; all PNGs decode successfully")
