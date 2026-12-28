# CPU weight residency on an 8 GiB Intel Mac

## Scope

This experiment asks how loading strategy affects elapsed time and resident memory for one warm quantized projection. It uses an Intel x86-64 Mac, a local GGML CPU kernel, a 5120 × 5120 Q4_K weight tensor, and two forward low-rank projections of ranks 64 and 32. The input is a deterministic numerical vector. The original model and adapters are external prerequisites for reproducing those specific numbers. No weights, character assets, prompts, footage, binaries, private receipts or third-party source are included.

## Protocol

Compute a direct reference and compare each of the 5,120 output floats bit for bit via a digest. Independently check the base projection before adding the two adapter deltas. Process panels of 64 rows (184,320 bytes), using a single queue worker with one, two or four outstanding panel owners. Compare repeated private read-only mappings with positional reads. Hold the stage and shared alias independently until the synchronous kernel completes. Check that a pending alias prevents reclamation and that all bindings clear after the final release. Use separate controls for a fresh mapping and an already retained mapping.

Rotate the six bounded cases and the fresh control. Run the retained control separately at the end. Exclude the first round per case. Report 14 warm samples per method across two untraced runs. Run an additional traced pass for ownership checks, excluding its times from the ranking. Allocate no substitute low-resolution workloads and never flush system caches.

| Method | Median wall time (ms) | Max sampled task RSS (MiB) |
|---|---:|---:|
| Retained direct mapping | 2.631 | 22.664 |
| Fresh direct mapping | 6.987 | 18.906 |
| Positional read, 1 slot | 7.134 | 8.598 |
| Positional read, 2 slots | 4.751 | 8.598 |
| Positional read, 4 slots | 4.683 | 8.598 |
| Remapped panels, 1 slot | 20.131 | 8.598 |
| Remapped panels, 2 slots | 15.912 | 8.598 |
| Remapped panels, 4 slots | 16.327 | 8.598 |

All 192 projection outputs agreed. The traced run checked 3,840 staging releases and 128 adapter groups. A separate queued-reader test demonstrated that retaining an extra mapping owner prevents destruction even after all store bindings clear. A failed alignment test was corrected by wrapping the page-aligned mapping base and retaining the tensor's original offset.

## Interpretation

Four-slot positional reads were about 1.4% faster than two in this sample. The difference is small. Four slots reserve twice the panel payload and equal sampled RSS does not imply equal allocation. The retained mapping was fastest when warm. It excludes initial setup and carries a larger resident set. The process reported zero physical disk reads in the timed comparisons. No cold-storage bandwidth, complete denoising speedup, visual quality or reduced system swap follows from this result.

The companion Python fixture benchmark reproduces the queue-depth and verification method only. It does not execute this native projection. The native runtime uses [GGML](https://github.com/ggml-org/ggml) and [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp). Their respective upstream licenses apply to their code. This report contains no redistributed implementation.

## Follow-up: actual full denoising-graph replay

At unchanged 512 × 640 geometry and 17 frames, replaying a saved denoising step was halted by the swap guard at 16/40 transformer blocks (592.09 seconds; peak working RAM 76.47%; system swap growth 471.33 MiB). No new latent was saved, so exact full-graph equivalence is unqualified. Checkpoint integrity passed. 1,157 tensor leases ended, but 48 mapping groups remained bound and zero retired. About 3,490 MiB of earlier logical mapped ranges had ended observed leases; this is not the amount of immediately reclaimable physical RAM. The retained initial 715.31 MiB mapping was reused. The actual graph rejected all 279 candidates for the bounded copy route; the large transformer weights remained direct-map-backed. Next work: establish graph-wide future-use and alias ownership, retire only verified last-use groups, and preserve all quality settings. An offline predictive swap-guard replay reserved 153 MiB against measured bursts and would have held earlier at block 14, 319.01 MiB. It is not deployed yet.
