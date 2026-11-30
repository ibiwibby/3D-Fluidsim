# Final demo

Open the three local HTML files directly in Edge or Chrome.

| Replay | File |
| --- | --- |
| Slosh with Liquid Surface, Speed, and Density views | `demo_slosh.html` |
| Refined waterfall and pillar | `waterfall_refined_dense.html` |
| Offset dam breaks | `demo_collision_offset.html` |

Play from the beginning of either dam replay to see its gate lift. The lift is a visual introduction. The recorded solver steps start after it opens.

The HTMLs are self-contained local build artifacts. The pillar replay alone is 141 MB. The repository contains the solver, viewer, and [rebuild commands](../results/README.md). Use those commands with the local VTI recordings to regenerate the replays in this folder. The slosh and offset collision exports use `--release-gate`.
