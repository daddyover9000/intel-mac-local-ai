# Intel Mac local AI — tested low-memory engineering

Open-source experiments for Intel macOS (2019 27-inch Intel iMac, six-core Core i5, 8 GiB RAM, Radeon Pro 570X 4 GiB VRAM). Numbers below are bounded local observations, not guarantees for other machines.

| Experiment | Result |
|---|---|
| Qwen 35B disk streaming, skip unnecessary optional preload and repacking | initialization 221s → 0.94s; 45.6% peak working RAM, zero extra swap in the startup test |
| Same prompt and model, prefill batch 36 → 256 | 33m39s → 18m07s total, byte-identical output, 47.2% peak RAM |
| [ToshLLM](https://github.com/engeldlgado/toshllm) 0.6B benchmark on Radeon | prefill 337 → 560 t/s, decode 65 → 73 t/s; semantic answers were not consistently correct, so speed alone is not qualification |
| ToshLLM 1.7B partial GPU (8 layers) | three answers exactly matched CPU, decode about +15%, peak 66%, no extra swap |
| ToshLLM 4B, eight layers + mmap/lazy | correct answers at ~11 t/s, ~61% peak RAM, 187 MiB new swap; CPU attempt stopped safely, no matched speed claim |
| ToshLLM 35B dynamic MoE | refused safely, 3.5 GiB required available VRAM vs 2.0 GiB detected; no model load, zero new swap |
| Darwin mmap advice (`MADV_DONTNEED` or `MADV_RANDOM`) | no measured RSS reduction in 12 comparisons |
| Bounded 256 KiB read-only windows, 4 MiB fixture | peak mapping RSS reduced 93.75%, exact bytes |
| Bounded copying with two live readers and simulated asynchronous transfers | 1,296 KiB vs 5,152 KiB peak RSS, 7.145 ms vs 6.761 ms median warm execution, exact bytes; **74.8% less mapping/copy RSS**, 5.7% slower on the small fixture; retaining all destinations eliminated the memory advantage |

## Safety and reproducibility
Admission below 70% working RAM; stop by 90%, earlier on rapid swap or memory pressure. Preserve 20% free disk and other applications. One heavy job at a time; no driver, firmware or operating-system changes. Synthetic byte and lifetime probes are not full-model speedups. Measure cold and warm I/O, actual native outputs, latency, throughput and resource consumption independently. Verify resource settings on each computer. Reference: [ToshLLM same-GPU community report](https://github.com/engeldlgado/toshllm/issues/13). [Blood compiler support](https://github.com/daddyover9000/blood-intel-mac).


## 2026-12-28 evening — native video checkpoint resource tests

Two actual native transformer blocks matched the previous activation byte-for-byte while reducing FFN workspace by 487.50 MiB each (45.4–45.8%), with isolated block time +4.3%/+6.9%; not a full-video speedup. A checkpoint restore fix eliminated one 125 MiB logical file pass, but a matched native block was slower (40.24→46.11 s) with higher process-accounted reads under different cache conditions. Adaptive checkpoint preservation passed real pause/resume. Separating optional status writes from the essential safety sampler allowed 4,046 actual checks, maximum gap 89.43 ms against the unchanged 250 ms deadline, peak working RAM 59.81%. A 173.52 MiB system swap-out burst still stopped the next block; attribution to any particular process is unsupported. Candidate pass 3 is saved at boundary 24/42, independent exact numerical references through 19 only, no decoded MP4. This documents both successes and limits. [Detailed report](https://github.com/daddyover9000/aniwan/blob/main/docs/engineering-2026-12-28-evening.md).
