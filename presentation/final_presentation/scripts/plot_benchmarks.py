#!/usr/bin/env python3
"""Export slosh timing data, runtime, and speedup figures from benchmark summaries."""
import csv
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
BENCHMARKS = HERE.parents[1] / 'benchmarks'
RESULTS = HERE / 'results'
THREADS = (1, 2, 4, 8, 16, 24, 32, 48, 72)


def load_rows():
    sources = [('Serial CPU', 1, BENCHMARKS / 'cpu/summary.csv')]
    sources += [('OpenMP', n, BENCHMARKS / f'cpu_threaded_runs/cpu_threaded_{n}/summary.csv')
                for n in THREADS]
    sources.append(('CUDA', None, BENCHMARKS / 'cuda/summary.csv'))
    rows = []
    workload = ('64', '32', '32', '16000', '80', '201')
    for backend, threads, path in sources:
        with path.open(newline='') as stream:
            row, = csv.DictReader(stream)
        fields = ('nx', 'ny', 'nz', 'completed_steps', 'output_every', 'snapshots')
        if tuple(row[key] for key in fields) != workload:
            raise ValueError(f'Unexpected benchmark workload in {path}')
        if backend == 'OpenMP' and int(row['cpu_threads']) != threads:
            raise ValueError(f'Thread count does not match folder name in {path}')
        rows.append(dict(backend=backend, threads=threads,
                         total_s=int(row['total_solver_ns']) / 1e9,
                         timestep_total_s=int(row['timestep_total_ns']) / 1e9,
                         mean_step_ms=float(row['timestep_mean_ns']) / 1e6,
                         median_step_ms=float(row['timestep_median_ns']) / 1e6,
                         p95_step_ms=float(row['timestep_p95_ns']) / 1e6,
                         step_ns_per_site=float(row['timestep_ns_per_site']),
                         snapshot_total_s=int(row['snapshot_total_ns']) / 1e9,
                         mean_snapshot_ms=float(row['snapshot_mean_ns']) / 1e6,
                         median_snapshot_ms=float(row['snapshot_median_ns']) / 1e6,
                         p95_snapshot_ms=float(row['snapshot_p95_ns']) / 1e6,
                         total_ms_per_step=float(row['end_to_end_ns_per_timestep']) / 1e6,
                         total_s_per_snapshot=float(row['end_to_end_ns_per_snapshot']) / 1e9,
                         total_ns_per_site_step=float(row['end_to_end_ns_per_site_per_timestep'])))
    serial = rows[0]
    for row in rows:
        row['end_to_end_speedup'] = serial['total_s'] / row['total_s']
        row['timestep_speedup'] = serial['mean_step_ms'] / row['mean_step_ms']
    return rows


def write_timing_table(rows, plt):
    sections = (
        ('Solver runtime and speedup', (
            ('Total (s)', 'total_s', '.3f'),
            ('Per step (ms)', 'total_ms_per_step', '.3f'),
            ('Per saved frame (s)', 'total_s_per_snapshot', '.3f'),
            ('Per site per step (ns)', 'total_ns_per_site_step', '.2f'),
            ('End-to-end speedup', 'end_to_end_speedup', '.2f×'),
            ('Timestep speedup', 'timestep_speedup', '.2f×'),
        )),
        ('Timestep timings', (
            ('Accumulated (s)', 'timestep_total_s', '.3f'),
            ('Mean (ms)', 'mean_step_ms', '.3f'),
            ('Median (ms)', 'median_step_ms', '.3f'),
            ('95th percentile (ms)', 'p95_step_ms', '.3f'),
            ('Per site and step (ns)', 'step_ns_per_site', '.2f'),
        )),
        ('Snapshot timings', (
            ('Accumulated (s)', 'snapshot_total_s', '.3f'),
            ('Mean (ms)', 'mean_snapshot_ms', '.3f'),
            ('Median (ms)', 'median_snapshot_ms', '.3f'),
            ('95th percentile (ms)', 'p95_snapshot_ms', '.3f'),
        )),
    )
    lines = [
        '# Slosh benchmark timings', '',
        'Each configuration ran once on a 64 × 32 × 32 grid with 16,000 timesteps '
        'and 201 saved snapshots. Speedups use the serial CPU as the baseline.', '',
    ]
    paper, ink, teal = '#F5F5F0', '#192C36', '#087F8C'
    fig, axes = plt.subplots(3, 1, figsize=(14, 11), facecolor=paper,
                             gridspec_kw={'left': .04, 'right': .96, 'top': .88, 'bottom': .07, 'hspace': .19})
    fig.text(.04, .965, 'Slosh benchmark timings', fontsize=23, weight='bold', color=ink, va='top')
    fig.text(.04, .925, '64 × 32 × 32 grid, 16,000 timesteps, 201 snapshots, one run per configuration',
             fontsize=12, color=ink, va='top')
    for ax, (title, columns) in zip(axes, sections):
        headers = ['Run', *(label for label, _, _ in columns)]
        matrix = []
        lines += [f'## {title}', '', '| ' + ' | '.join(headers) + ' |',
                  '| :--- | ' + ' | '.join(['---:'] * len(columns)) + ' |']
        for row in rows:
            label = row['backend']
            if label == 'OpenMP':
                label += f" ({row['threads']} {'thread' if row['threads'] == 1 else 'threads'})"
            cells = [label]
            for _, key, spec in columns:
                suffix = '×' if spec.endswith('×') else ''
                cells.append(format(row[key], spec.removesuffix('×')) + suffix)
            matrix.append(cells)
            lines.append('| ' + ' | '.join(cells) + ' |')
        lines.append('')

        ax.set_axis_off()
        ax.set_title(title, loc='left', fontsize=15, color=ink, weight='bold', pad=5)
        label_width = .17
        table = ax.table(cellText=matrix, colLabels=headers, cellLoc='right',
                         colWidths=[label_width] + [(1 - label_width) / len(columns)] * len(columns),
                         bbox=[0, 0, 1, 1])
        table.auto_set_font_size(False)
        table.set_fontsize(10)
        for (r, c), cell in table.get_celld().items():
            cell.set_linewidth(0)
            cell.PAD = .06
            cell.set_facecolor(teal if r == 0 else '#DBEEEB' if r == len(matrix)
                               else '#E7EFED' if r % 2 == 0 else paper)
            cell.get_text().set(color='white' if r == 0 else ink,
                                weight='bold' if r in (0, len(matrix)) else 'normal',
                                ha='left' if c == 0 else 'right')
    lines += [
        'Total time includes solver setup, timesteps, and snapshot handling. '
        'Per saved frame divides the whole run by 201. Snapshot timings '
        'measure field extraction, diagnostics, and writes for each saved frame.', '',
        'Source: CPU, OpenMP, and CUDA `summary.csv` files under `benchmarks/`.', '',
    ]
    (RESULTS / 'slosh_timing_table.md').write_text('\n'.join(lines), encoding='utf-8')
    fig.text(.04, .044, 'Speedups use the serial CPU baseline. Total time includes setup, timesteps, and snapshot handling.',
             fontsize=10, color=ink)
    fig.text(.04, .027, 'Snapshot timings measure field extraction, diagnostics, and file writes for each saved frame.',
             fontsize=10, color=ink)
    for extension in ('png', 'svg'):
        fig.savefig(RESULTS / f'slosh_timing_table.{extension}', dpi=200)
    plt.close(fig)


def main():
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib.ticker import FixedLocator, FuncFormatter

    rows = load_rows()
    RESULTS.mkdir(parents=True, exist_ok=True)
    with (RESULTS / 'slosh_timings.csv').open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    write_timing_table(rows, plt)

    paper, ink, teal, blue = '#F5F5F0', '#192C36', '#087F8C', '#486D9F'
    fig, ax = plt.subplots(figsize=(9.75, 4.8), constrained_layout=True, facecolor=paper)
    ax.set_facecolor(paper)
    ax.plot(THREADS, [r['total_s'] for r in rows[1:-1]], color=teal, marker='o', lw=2.5, label='OpenMP CPU')
    for row, color in ((rows[0], '#69787B'), (rows[-1], blue)):
        ax.axhline(row['total_s'], color=color, ls='--', lw=1.7, label=row['backend'])
    ax.annotate(f"{rows[-2]['total_s']:.1f} s", (72, rows[-2]['total_s']), xytext=(0, 12), textcoords='offset points',
                ha='right', color=teal, fontsize=11, weight='bold')
    ax.annotate(f"{rows[-1]['total_s']:.2f} s", (72, rows[-1]['total_s']), xytext=(0, 8), textcoords='offset points',
                ha='right', color=blue, fontsize=11, weight='bold')
    ax.set(xscale='log', yscale='log', ylim=(3.5, 1100), xlim=(0.88, 78),
           xlabel='CPU threads', ylabel='Total solver time (s)', title='Slosh runtime by CPU thread count')
    ax.xaxis.set_major_locator(FixedLocator(THREADS))
    ax.xaxis.set_major_formatter(FuncFormatter(lambda x, _: f'{x:g}'))
    ax.yaxis.set_major_locator(FixedLocator([5, 10, 20, 50, 100, 200, 500, 1000]))
    ax.yaxis.set_major_formatter(FuncFormatter(lambda y, _: f'{y:g}'))
    ax.tick_params(which='minor', bottom=False, left=False)
    ax.tick_params(colors=ink, labelsize=10)
    ax.set_axisbelow(True)
    ax.grid(axis='y', color='#CCD6D6', linewidth=0.75)
    ax.spines[['top', 'right']].set_visible(False)
    ax.spines[['bottom', 'left']].set_color('#869798')
    ax.legend(loc='center left', frameon=False)
    for extension in ('png', 'svg'):
        fig.savefig(RESULTS / f'slosh_runtime.{extension}', dpi=200)
    plt.close(fig)

    fig, axes = plt.subplots(1, 2, sharey=True, figsize=(12, 4.5),
                             constrained_layout=True, facecolor=paper)
    fig.suptitle('Slosh speedup relative to the serial CPU', color=ink, fontsize=17)
    counts = range(len(THREADS))
    cuda_x = len(THREADS) + 0.55
    for ax, key, title in zip(axes, ('total_s', 'mean_step_ms'),
                              ('End-to-end solver time', 'Mean timestep time')):
        cpu_speedups = [rows[0][key] / row[key] for row in rows[1:-1]]
        cuda_speedup = rows[0][key] / rows[-1][key]
        ax.set_facecolor(paper)
        ax.axhline(1, color='#69787B', ls='--', lw=1.4)
        ax.plot(counts, cpu_speedups, color=teal, marker='o', lw=2.3)
        ax.scatter(cuda_x, cuda_speedup, color=blue, marker='D', s=46, zorder=3)
        ax.annotate(f'{cpu_speedups[-1]:.2f}×', (counts[-1], cpu_speedups[-1]),
                    xytext=(0, 9), textcoords='offset points', ha='right', color=teal, weight='bold')
        ax.annotate(f'{cuda_speedup:.1f}×', (cuda_x, cuda_speedup),
                    xytext=(0, 9), textcoords='offset points', ha='right', color=blue, weight='bold')
        ax.set(title=title, xlabel='OpenMP thread count and CUDA', yscale='log',
               ylim=(0.85, 700), xlim=(-0.5, cuda_x + 0.55))
        ax.set_xticks([*counts, cuda_x], [*(str(n) for n in THREADS), 'CUDA'])
        ax.get_xticklabels()[-1].set_color(blue)
        ax.yaxis.set_major_locator(FixedLocator([1, 2, 5, 10, 20, 50, 100, 200, 500]))
        ax.yaxis.set_major_formatter(FuncFormatter(lambda y, _: f'{y:g}×'))
        ax.tick_params(axis='y', which='minor', left=False)
        ax.set_axisbelow(True)
        ax.grid(axis='y', color='#CCD6D6', linewidth=0.75)
        ax.spines[['top', 'right']].set_visible(False)
    axes[0].set_ylabel('Speedup (log scale)')
    for extension in ('png', 'svg'):
        fig.savefig(RESULTS / f'slosh_speedup.{extension}', dpi=200)
    plt.close(fig)


if __name__ == '__main__':
    main()
