# Local benchmark results

Measured 2026-12-30, UTC+05:30 by the Windows host clock. Revision 1512fb13232aaa4dd6256ee68f063ab3f91ab723. Runtime image raftkv-local, sha256:dea0987576234bafe1c62e78deb6a9dba6be76324c00373951bd2c9a0a481336. See [throughput rows](../benchmarks/raw/throughput.jsonl) and [failover probes](../benchmarks/raw/failover.jsonl). Run python scripts/benchmark.py for the per-revision summary.

## Environment

Windows 11 Home 10.0.26300, Intel Core i7-1355U, 16 GiB physical memory. Docker Desktop Linux engine 29.10.2 with 12 logical CPUs and 8,177,598,464 bytes of memory. Compose v5.8.1, Python 3.12.0, Ubuntu 24.04 amd64, GCC 13.3.0, gRPC 1.51.1, protobuf 3.21.12, CMake Release. [Package inventory](packages.tsv).

Three servers, one client container. The leader and one follower must sync an entry to form a majority. Metadata including the commit marker also uses fdatasync. Reads go through the log. Cache capacity 128 per voter. Heartbeat 70 ms, elections 350 to 650 ms randomized, peer timeout 150 ms, server operation wait 1200 ms, client deadline 1800 ms. No changes to durability or quorum during measurement.

## Native throughput

Four concurrent closed-loop C++ clients. Each logical operation includes leader status discovery, gRPC, replication, application and response. Each scenario preloads its key space and warms up for 3 seconds. Three 20-second trials per row, seeds 43, 44 and 45, 128-byte values, uniform key selection, no count limit. A GET must return the expected value. Latency columns give medians of the three within-trial successful latency percentiles in milliseconds. Throughput is successful operations divided by elapsed monotonic seconds including drain.

| Workload | Keys | Successes | Median ops/s | Trial range | p50 | p95 | p99 | GET hit rate |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| PUT only | 256 | 7252 | 117.32 | 110.54-134.29 | 32.81 | 49.22 | 56.02 | n/a |
| GET only | 256 | 6862 | 113.41 | 111.06-118.15 | 34.20 | 50.01 | 61.81 | 50.84% |
| 50% GET | 256 | 7283 | 126.86 | 104.58-132.31 | 30.27 | 45.62 | 54.12 | 50.55% |
| 90% GET, high locality | 16 | 7341 | 116.44 | 112.70-137.48 | 32.57 | 47.69 | 53.18 | 100% |

28,738 attempts over 240.2953 measured seconds, zero failed or timed out (0% observed). Raw maximum latency and actual trial durations are in JSONL. Cache rates use summed leader-side hits divided by hits plus misses across the entire workload including warm-up. The raw committed delta also counts preload and warm-up. All trials ended in term 19. The small hot set fits the cache, but different access ratios and ongoing replication costs prevent inferring a cache speedup.

## Externally observed recovery

One Python coordinator first commits a preflight PUT. A worker timestamps the start with time.monotonic_ns immediately before invoking docker kill on the discovered leader. Concurrent CLI probes issue distinct PUTs with bounded discovery. Stop at the first successful response through a different leader. Verify its higher term and majority agreement, then restart the killed member and wait for convergence before repeating.

| Trials | Unsuccessful | Minimum | Median | Mean | p95 | Maximum |
|---:|---:|---:|---:|---:|---:|---:|
| 10 | 0 | 609 ms | 875 ms | 845 ms | 1109 ms | 1109 ms |

No failed or timed-out logical probes. Internal discovery may encounter unreachable nodes before a successful PUT. This experiment includes Docker invocation, client launch, discovery and replication. It does not separately time the election. Docker kill returned after 515 to 1000 ms (mean 734.3 ms), overlapping probes, so subtracting this would be misleading. Nearest-rank p95 equals the maximum for ten samples.

## Limits

Single laptop, shared VM, existing journal, background host activity, small trial counts and no WAN. The sanitizer build overlapped part of failover testing. No production availability or tail latency guarantee follows from these observations. Five voters were smoke tested separately. No five-voter speed comparison was measured.
