# Slosh benchmark timings

Each configuration ran once on a 64 × 32 × 32 grid with 16,000 timesteps and 201 saved snapshots. Speedups use the serial CPU as the baseline.

## Solver runtime and speedup

| Run | Total (s) | Per step (ms) | Per saved frame (s) | Per site per step (ns) | End-to-end speedup | Timestep speedup |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| Serial CPU | 668.700 | 41.794 | 3.327 | 637.72 | 1.00× | 1.00× |
| OpenMP (1 thread) | 633.200 | 39.575 | 3.150 | 603.87 | 1.06× | 1.06× |
| OpenMP (2 threads) | 497.024 | 31.064 | 2.473 | 474.00 | 1.35× | 1.35× |
| OpenMP (4 threads) | 399.341 | 24.959 | 1.987 | 380.84 | 1.67× | 1.68× |
| OpenMP (8 threads) | 258.085 | 16.130 | 1.284 | 246.13 | 2.59× | 2.61× |
| OpenMP (16 threads) | 183.192 | 11.450 | 0.911 | 174.71 | 3.65× | 3.70× |
| OpenMP (24 threads) | 156.884 | 9.805 | 0.781 | 149.62 | 4.26× | 4.34× |
| OpenMP (32 threads) | 144.453 | 9.028 | 0.719 | 137.76 | 4.63× | 4.72× |
| OpenMP (48 threads) | 125.963 | 7.873 | 0.627 | 120.13 | 5.31× | 5.45× |
| OpenMP (72 threads) | 119.322 | 7.458 | 0.594 | 113.79 | 5.60× | 5.84× |
| CUDA | 5.128 | 0.320 | 0.026 | 4.89 | 130.41× | 394.95× |

## Timestep timings

| Run | Accumulated (s) | Mean (ms) | Median (ms) | 95th percentile (ms) | Per site and step (ns) |
| :--- | ---: | ---: | ---: | ---: | ---: |
| Serial CPU | 665.042 | 41.565 | 40.948 | 46.409 | 634.23 |
| OpenMP (1 thread) | 629.422 | 39.339 | 38.840 | 43.750 | 600.26 |
| OpenMP (2 threads) | 493.628 | 30.852 | 30.618 | 35.794 | 470.76 |
| OpenMP (4 threads) | 395.180 | 24.699 | 25.057 | 30.151 | 376.87 |
| OpenMP (8 threads) | 254.574 | 15.911 | 15.726 | 20.786 | 242.78 |
| OpenMP (16 threads) | 179.855 | 11.241 | 10.840 | 16.006 | 171.52 |
| OpenMP (24 threads) | 153.258 | 9.579 | 9.054 | 14.173 | 146.16 |
| OpenMP (32 threads) | 140.995 | 8.812 | 8.336 | 13.433 | 134.46 |
| OpenMP (48 threads) | 122.067 | 7.629 | 7.096 | 12.194 | 116.41 |
| OpenMP (72 threads) | 113.855 | 7.116 | 6.539 | 11.535 | 108.58 |
| CUDA | 1.684 | 0.105 | 0.096 | 0.149 | 1.61 |

## Snapshot timings

| Run | Accumulated (s) | Mean (ms) | Median (ms) | 95th percentile (ms) |
| :--- | ---: | ---: | ---: | ---: |
| Serial CPU | 3.611 | 17.965 | 16.795 | 26.553 |
| OpenMP (1 thread) | 3.733 | 18.574 | 16.242 | 24.484 |
| OpenMP (2 threads) | 3.351 | 16.671 | 15.932 | 21.769 |
| OpenMP (4 threads) | 4.125 | 20.520 | 17.246 | 33.554 |
| OpenMP (8 threads) | 3.483 | 17.330 | 15.634 | 24.237 |
| OpenMP (16 threads) | 3.308 | 16.457 | 15.168 | 24.742 |
| OpenMP (24 threads) | 3.593 | 17.875 | 15.472 | 26.401 |
| OpenMP (32 threads) | 3.431 | 17.069 | 15.168 | 24.349 |
| OpenMP (48 threads) | 3.859 | 19.198 | 17.311 | 30.235 |
| OpenMP (72 threads) | 5.402 | 26.873 | 17.545 | 36.950 |
| CUDA | 3.054 | 15.193 | 14.385 | 20.145 |

Total time includes solver setup, timesteps, and snapshot handling. Per saved frame divides the whole run by 201. Snapshot timings measure field extraction, diagnostics, and writes for each saved frame.

Source: CPU, OpenMP, and CUDA `summary.csv` files under `benchmarks/`.
