# Final demo

Open the three local HTML files directly in Edge or Chrome.

| Replay | File |
| --- | --- |
| Slosh with Liquid Surface, Speed, and Density views | [demo_slosh.html](demo_slosh.html) |
| Refined waterfall and pillar | [waterfall_refined_dense.html](waterfall_refined_dense.html) |
| Offset dam breaks | [demo_collision_offset.html](demo_collision_offset.html) |

Play from the beginning of either dam replay to see its gate lift. The lift is a visual introduction. The recorded solver steps start after it opens.

The HTMLs are self-contained. The 141 MB pillar replay uses Git LFS. To retrieve it in a local checkout, install Git LFS, then run `git lfs install` and `git lfs pull` from the repository root. You can also download the pillar file from its GitHub file page.

The [rebuild commands](../results/README.md) use the original VTI recordings. The slosh and offset collision exports use `--release-gate`.
