# Read-only tensor window research for macOS

Experimental CPU microbenchmark, tested on Intel macOS with Python 3.9. No dependencies beyond the standard library and macOS system interfaces. No renderer, weights, personal content, training data or third-party source is distributed. The transfer worker simulates asynchronous staging in CPU memory. It makes no calls to a GPU.

## Reproduce in a fresh directory

Use an idle machine. Pass your actual installed RAM in bytes. The example below is for 8 GiB. The test lock covers only processes cooperating on that file. Use a real shared job lock if concurrent workloads are possible.

    python3 -B fixture.py
    python3 -B sweep.py sample.bin test.lock 37 14745600 --physical-bytes 8589934592 > sample.jsonl
    python3 -B report.py < sample.jsonl

The fixture generator refuses to overwrite files. Compare its printed SHA-256 with the recorded values. The benchmark rejects incomplete, changed or mismatched reads. The reporter rejects nonzero disk I/O for the warm comparison. Keep the raw data if this happens and analyze cold access separately. Never force a global cache purge.

The interface accepts an existing regular file, lock, absolute byte offset and positive range length up to 32 MiB. Use only immutable local inputs you are authorized to read. Never truncate or modify a mapped file. The direct control maps the entire file virtually but touches only the specified range. Use the synthetic fixture for publication. Do not upload private inputs, personal paths or private content hashes.

## Interpretation

An independent pread reference and a direct view are followed by three rotated rounds of 1, 2 and 4 outstanding 256 KiB owners with a fixed two-worker pool. Each owner waits for its alias reader and transfer verification. The synchronous producer closes each source mapping before publishing the copy. Increasing slots changes queue depth, not model batch size. Logical MiB/s includes hashing, staging and thread overhead. Physical MiB/s uses Darwin process disk counters. Source time covers producer acquisition and drain time covers ordered hashing and worker completion waits. Background worker time overlaps both. RSS includes allocator reuse. Working memory and swap are sampled system-wide. No continuously enforced system guarantee is implied.

Default pilot limits require less than 63% working RAM at admission, stop at 81%, pressure free above 16.5%, at least 22% free storage and less than 172 MiB swap-out growth across the short sweep. The monitor checks before and after each arm and periodically during longer operations. This is a diagnostic, not an inference guard.

In two private 14,745,600-byte CPU trials, all range hashes matched. Median warm 1/2/4-slot times were 117.59/91.91/92.94 ms and 144.27/110.02/100.97 ms. The second adds timing instrumentation. All window trials had zero process disk I/O. The order of the two deeper queues changed. Neither end-to-end inference speed nor reduced swap was established. No private data is needed to reproduce the method.
