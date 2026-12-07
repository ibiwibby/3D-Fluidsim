"""Regenerate report figures and the numeric tables from the archived Vista logs."""
import csv
import io
import tarfile
from pathlib import Path
from statistics import median

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parents[1]
DATA, FIG = ROOT / "evidence", ROOT / "figures"
FIG.mkdir(exist_ok=True)
ORANGE, DARK = "#ae4800", "#283744"
plt.rcParams.update({"font.size": 10, "axes.spines.top": False, "axes.spines.right": False,
                     "pdf.fonttype": 42, "axes.labelcolor": DARK, "text.color": DARK})

def read_archive(job, member):
    archive, = DATA.glob(f"*{job}*.tar.gz")
    with tarfile.open(archive) as bundle:
        stream = bundle.extractfile(archive.name[:-7] + "/" + member)
        return list(csv.DictReader(io.TextIOWrapper(stream)))

def save(fig, name):
    fig.tight_layout()
    fig.savefig(FIG / (name + ".pdf"), bbox_inches="tight")
    plt.close(fig)

with (DATA / "slosh_timings.csv").open() as stream:
    omp = [r for r in csv.DictReader(stream) if r["backend"] == "OpenMP"]
threads = [int(r["threads"]) for r in omp]
speedup = [float(omp[0]["total_s"])/float(r["total_s"]) for r in omp]
fig, ax = plt.subplots(figsize=(6.9, 2.5))
ax.plot(threads, threads, "--", color="#777777", label="Ideal")
ax.plot(threads, speedup, "o-", color=ORANGE, label="Measured")
ax.set(xscale="log", yscale="log", xlabel="OpenMP threads", ylabel="Speedup over one thread")
ax.set_xticks(threads, labels=threads)
ax.set_yticks([1,2,4,8,16,32,72], labels=[1,2,4,8,16,32,72])
ax.legend(frameon=False)
ax.grid(axis="y", alpha=.2)
save(fig, "cpu-scaling")

rows = read_archive("YLFjMV", "summary.csv")
grids = dict.fromkeys(r["grid"] for r in rows if r["case"].startswith("sweep"))
fig, ax = plt.subplots(figsize=(6.9, 2.65))
for i, grid in enumerate(grids):
    group = [r for r in rows if r["grid"] == grid and r["case"].startswith("sweep")]
    assert len(group)==3 and all(int(r["completed_steps"])==600 for r in group)
    times = [float(r["total_seconds"]) for r in group]
    ax.scatter([i]*3,times, color=DARK, marker="_", s=140)
    ax.scatter(i,median(times), marker="o", color=ORANGE, zorder=3)
    print(grid, median(times), median(float(r["million_sites_per_second"]) for r in group))
ax.set_xticks(range(len(grids)),labels=[s.replace("x","×") for s in grids])
ax.set(xlabel="Lattice dimensions (sites)", ylabel="Solver time (s)", ylim=(0,2.7))
ax.grid(axis="y", alpha=.2)
save(fig, "grid-sweep")

names = ["slosh","offset-collision","waterfall-pillar"]
summaries = [read_archive("hmhupr", f"{case}/timings/cuda/summary.csv")[0] for case in names]
fig, ax = plt.subplots(figsize=(7.0,2.5))
left = [0.0]*3
for col, label, color, hatch in [("timestep_total_ns","Timestep",DARK,""),("snapshot_total_ns","Snapshot",ORANGE,"//"),(None,"Residual","#d2d6d8","..")]:
    width = [float(r[col])/1e9 if col else float(r["total_solver_ns"])/1e9-start for start,r in zip(left,summaries)]
    ax.barh(names,width,left=left,label=label,color=color,hatch=hatch,edgecolor="white")
    left = [a+b for a,b in zip(left,width)]
ax.set(xlabel="Elapsed solver time (s)")
ax.legend(loc="lower center",bbox_to_anchor=(.5,1),ncol=3,frameon=False)
save(fig, "gpu-phases")

cpu = read_archive("FSWsjp","serial/frames/diagnostics.csv")
gpu = read_archive("hmhupr","slosh/frames/diagnostics.csv")
assert len(cpu)==len(gpu)==201 and [r["step"] for r in cpu]==[r["step"] for r in gpu]
fig, axes = plt.subplots(1,2,figsize=(7.1,2.65))
for ax,field,unit in zip(axes,["interface_cells","max_speed"],["Interface sites (count)","Max speed (sites/step)"]):
    for records,style,color,label in [(cpu,"-",DARK,"Serial"),(gpu,"--",ORANGE,"CUDA")]:
        ax.plot([int(r["step"]) for r in records],[float(r[field]) for r in records],style,color=color,label=label)
    ax.set(xlabel="Timestep",ylabel=unit)
axes[1].legend(frameon=False)
save(fig, "slosh-agreement")
for field in ["liquid_mass","interface_cells","max_speed","bulk_kinetic_energy"]:
    scale = max(abs(float(r[field])) for r in cpu)
    error = max(abs(float(a[field])-float(b[field])) for a,b in zip(cpu,gpu))
    print(field, "max absolute difference",error,"relative to serial peak",error/scale)
for r in summaries:
    print(r["total_solver_ns"],r["timestep_total_ns"],r["snapshot_total_ns"])


print("Historical Vista slosh totals (seconds)")
with (DATA / "slosh_timings.csv").open() as stream:
    for result in csv.DictReader(stream):
        print(result["backend"], result["threads"], result["total_s"])
print("December Vista CPU totals (seconds)")
for result in read_archive("FSWsjp", "summary.csv"):
    print(result["case"], float(result["total_solver_ns"]) / 1e9)
print("December Vista scene table: steps, snapshots, seconds and snapshot share (%)")
for case, result in zip(names, summaries):
    total = float(result["total_solver_ns"])
    print(case, result["completed_steps"], result["snapshots"], total / 1e9,
          100 * float(result["snapshot_total_ns"]) / total)
