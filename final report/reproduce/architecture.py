"""Draw the execution and replay architecture."""
from pathlib import Path
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch

fig, ax = plt.subplots(figsize=(7.5,4.4))
ax.set(xlim=(0,10),ylim=(0,7))
ax.axis("off")
def box(x,y,w,h,title,detail,accent=False):
    ax.add_patch(FancyBboxPatch((x,y),w,h,boxstyle="round,pad=0.04,rounding_size=.08",
                  facecolor="#fbf1e8" if accent else "#f4f5f5",edgecolor="#49545b"))
    ax.text(x+w/2,y+h*.68,title,ha="center",va="center",weight="bold",fontsize=10)
    ax.text(x+w/2,y+h*.29,detail,ha="center",va="center",fontsize=8.6)
def arrow(start,end):
    ax.annotate("",xy=end,xytext=start,arrowprops=dict(arrowstyle="-|>",color="#424e56",lw=1.3))
box(2.6,5.85,4.8,.95,"Host control thread","Scene, grid, launches and timestep clock")
box(.12,3.93,4.58,1.18,"CPU backend","Serial loop or OpenMP team\nStatic site ranges; barrier between passes")
box(5.3,3.93,4.58,1.18,"CUDA backend","One thread per site; ordered kernels\nDevice populations, mass, types and scratch",True)
arrow((4,5.83),(2.5,5.14)); arrow((6,5.83),(7.5,5.14))
ax.text(2.25,3.39,"Host arrays",ha="center",fontsize=8.5)
ax.text(7.8,3.38,"Blocking counter / field readback",ha="center",fontsize=8.5)
arrow((2.7,3.91),(3.8,2.99)); arrow((7.3,3.91),(6.2,2.99))
box(2.24,2.02,5.52,.93,"Host snapshot writer","Diagnostics + VTI field arrays + PVD time index")
arrow((4.6,1.99),(2.5,1.1))
box(.12,.1,4.58,.97,"Python importer","Compress fields and embed in HTML")
box(5.3,.1,4.58,.97,"Browser replay","JS frame cache → mesh / texture → WebGL",True)
arrow((4.76,.6),(5.23,.6))
fig.savefig(Path(__file__).resolve().parents[1]/"figures"/"architecture.pdf",bbox_inches="tight",pad_inches=.02)
