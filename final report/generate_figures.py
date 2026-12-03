"""Rebuild report plots from the committed presentation aggregate and raw CPU summaries."""
import csv
from pathlib import Path
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
ROOT = Path(__file__).resolve().parents[1]
OUT = Path(__file__).resolve().parent / 'figures'
OUT.mkdir(exist_ok=True)
with (ROOT/'presentation/final_presentation/results/slosh_timings.csv').open() as f:
    rows = list(csv.DictReader(f))
serial, gpu = rows[0], rows[-1]
cpu = rows[1:-1]
for row in cpu:
    p = ROOT/f"benchmarks/cpu_threaded_runs/cpu_threaded_{row['threads']}/summary.csv"
    with p.open() as f:
        raw, = csv.DictReader(f)
    assert (raw['nx'],raw['ny'],raw['nz'],raw['completed_steps'],raw['snapshots']) == ('64','32','32','16000','201')
    assert abs(float(row['total_s'])-int(raw['total_solver_ns'])/1e9)<1e-8
plt.rcParams.update({'font.size': 10, 'svg.fonttype': 'none'})
def save(fig, name):
    fig.savefig(OUT/f'{name}.svg', bbox_inches='tight')
    fig.savefig(OUT/f'{name}.png', dpi=180, bbox_inches='tight')
    plt.close(fig)
fig, ax = plt.subplots(figsize=(6.8,3.1))
n = [int(r['threads']) for r in cpu]
ax.plot(n,[float(cpu[0]['total_s'])/float(r['total_s']) for r in cpu],'ko-',label='Measured (OpenMP 1-thread baseline)')
ax.plot(n,n,'k--',label='Ideal')
ax.set(xlabel='CPU threads',ylabel='End-to-end speedup (×)',title='Vista GH200 • 64 × 32 × 32 slosh • one run/configuration')
ax.legend(fontsize=8); ax.grid(alpha=.25)
save(fig,'cpu_scaling')
fig, ax = plt.subplots(figsize=(6.8,3.1))
for r, marker, label in [(serial,'o','Serial CPU'),(cpu[-1],'^','OpenMP (72 threads)'),(gpu,'s','CUDA')]:
    ax.scatter([65536],[float(r['total_s'])],marker=marker,facecolors='none',edgecolors='black',label=label)
ax.set(xlabel='Lattice sites (one measured size)',ylabel='Total solver time (s)',yscale='log',xlim=(60000,71000),title='Vista GH200 • 16,000 steps / 201 snapshots • one run/configuration')
ax.set_xticks([65536]); ax.legend(fontsize=8); ax.grid(alpha=.25)
save(fig,'problem_size')
fig, ax = plt.subplots(figsize=(6.8,2.6))
total = float(gpu['total_s']); step = float(gpu['timestep_total_s']); snap = float(gpu['snapshot_total_s'])
left = 0
for value,label,hatch in [(step,'Timesteps + validation','//'),(snap,'Snapshots: copies + CPU + I/O','xx'),(total-step-snap,'Residual setup / cleanup','..')]:
    ax.barh([0],[value],left=left,color='white',edgecolor='black',hatch=hatch,label=label)
    ax.text(left+value/2,0,f'{value:.3f} s',ha='center',va='center',fontsize=8)
    left+=value
ax.set(xlabel='Elapsed time (s)',yticks=[],title='Vista GH200 CUDA • 64 × 32 × 32 slosh • one run')
ax.legend(loc='upper center',bbox_to_anchor=(.5,-.3),fontsize=8,ncol=1)
save(fig,'phases')
print('Generated six figure files; all nine OpenMP totals match raw summaries.')
