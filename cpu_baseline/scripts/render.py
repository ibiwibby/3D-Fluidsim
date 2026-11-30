"""Render saved CPU fields. Numerical plotting only; never runs a fluid solver."""
import argparse
import csv
from pathlib import Path
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation, PillowWriter


def main():
    p = argparse.ArgumentParser()
    p.add_argument("folder", type=Path)
    args = p.parse_args()
    with (args.folder / "slices.csv").open() as f:
        rows = list(csv.DictReader(f))
    steps = sorted({int(r["step"]) for r in rows})
    n = max(int(r["a"]) for r in rows) + 1
    fields = np.full((len(steps), 3, n, n, 4), np.nan)
    lookup = {t: i for i, t in enumerate(steps)}
    for r in rows:
        idx = lookup[int(r["step"])], int(r["plane"]), int(r["b"]), int(r["a"])
        if np.isfinite(fields[idx]).any():
            raise ValueError("Duplicate cell")
        fields[idx] = [float(r[k]) for k in ("rho", "ux", "uy", "uz")]
    if not np.isfinite(fields).all() or not (fields[..., 0] > 0).all():
        raise ValueError("Incomplete or invalid fields")
    speed = np.linalg.norm(fields[..., 1:], axis=-1)
    fig, axes = plt.subplots(1, 3, figsize=(14, 5), layout="constrained")
    fig.patch.set_facecolor("#101923")
    images, arrows = [], []
    stride = max(1, n // 12)
    yy, xx = np.mgrid[0:n:stride, 0:n:stride]
    components = [(1, 2), (1, 3), (2, 3)]
    for plane, (ax, label) in enumerate(zip(axes, ["XY", "XZ", "YZ"])):
        ax.set_title(f"{label} central slice", color="white")
        ax.tick_params(colors="white")
        images.append(ax.imshow(speed[0, plane], origin="lower", cmap="magma", vmin=0, vmax=speed.max()))
        c1, c2 = components[plane]
        arrows.append(ax.quiver(xx, yy, fields[0, plane, ::stride, ::stride, c1],
                               fields[0, plane, ::stride, ::stride, c2], color="white",
                               scale=0.5, width=0.004))
    cb = fig.colorbar(images[0], ax=axes, shrink=.75, label="Speed (lattice units)")
    cb.ax.yaxis.label.set_color("white")
    cb.ax.tick_params(colors="white")
    title = fig.suptitle("", color="white", fontsize=16)

    def update(i):
        title.set_text(f"CPU D3Q27 | {n}³ Taylor–Green vortex | timestep {steps[i]}")
        for plane in range(3):
            images[plane].set_data(speed[i, plane])
            c1, c2 = components[plane]
            arrows[plane].set_UVC(fields[i, plane, ::stride, ::stride, c1],
                                 fields[i, plane, ::stride, ::stride, c2])
        return images + arrows + [title]

    update(0)
    fig.savefig(args.folder / "initial.png", dpi=150, facecolor=fig.get_facecolor())
    animation = FuncAnimation(fig, update, frames=len(steps), interval=100)
    animation.save(args.folder / "vortex.gif", writer=PillowWriter(fps=10), dpi=100)
    update(len(steps)-1)
    fig.savefig(args.folder / "final.png", dpi=150, facecolor=fig.get_facecolor())
    plt.close(fig)
    with (args.folder / "diagnostics.csv").open() as f:
        diagnostics = list(csv.DictReader(f))
    fig, ax = plt.subplots(figsize=(7, 4), layout="constrained")
    ax.plot([int(r["step"]) for r in diagnostics], [float(r["mean_kinetic_energy"]) for r in diagnostics])
    ax.set(xlabel="Timestep", ylabel="Mean kinetic energy", title="Measured 3D vortex decay")
    ax.grid(alpha=.3)
    fig.savefig(args.folder / "energy.png", dpi=150)
    plt.close(fig)
    # Read full 3D snapshots, independent of the slice CSV, for a volume preview.
    fig = plt.figure(figsize=(13, 6), layout="constrained")
    for panel, step in enumerate((steps[0], steps[-1]), 1):
        lines = (args.folder / f"flow_{step:06d}.vtk").read_text().splitlines()
        vector_start = lines.index("VECTORS velocity double") + 1
        values = np.fromstring(" ".join(lines[vector_start:]), sep=" ")
        if values.size != n**3 * 3 or not np.isfinite(values).all():
            raise ValueError("Invalid VTK vector volume")
        velocity = values.reshape(n, n, n, 3)
        stride3 = max(1, n // 7)
        zz, yy, xx = np.mgrid[0:n:stride3, 0:n:stride3, 0:n:stride3]
        sampled = velocity[::stride3, ::stride3, ::stride3]
        magnitude = np.linalg.norm(sampled, axis=-1)
        colors = plt.cm.magma(magnitude.ravel() / speed.max())
        ax = fig.add_subplot(1, 2, panel, projection="3d")
        ax.quiver(xx.ravel(), yy.ravel(), zz.ravel(), sampled[..., 0].ravel(),
                  sampled[..., 1].ravel(), sampled[..., 2].ravel(),
                  length=n*2, normalize=False, colors=colors, linewidth=.8)
        ax.set(xlim=(0,n), ylim=(0,n), zlim=(0,n), xlabel="x", ylabel="y", zlabel="z",
               title=f"3D velocity field — timestep {step}")
        ax.set_box_aspect((1,1,1))
        ax.view_init(elev=24, azim=-55)
    fig.suptitle("CPU D3Q27: sampled velocity vectors (fixed scale)")
    fig.savefig(args.folder / "volume.png", dpi=150)
    plt.close(fig)
    print(f"Rendered {len(steps)} frames with fixed color/arrow scales from {len(rows)} validated slice records")


if __name__ == "__main__":
    main()
