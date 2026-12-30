# RaftKV local acceptance audit

Local implementation and measurements completed on the host date 2026-12-30. The latest local verification passed all 21 tests in Release, AddressSanitizer and ThreadSanitizer. The three-node fault suite and five-voter smoke test also passed.

## Repository map

| Location | Purpose |
|---|---|
| CMakeLists.txt, Dockerfile, kv.proto | Build stages, protobuf generation, gRPC and test targets |
| src/config.hpp, src/server.cpp, src/core.hpp | Configuration, gRPC, election timer, per-peer workers and Raft rules |
| src/wal.hpp, src/state.hpp | Synced journal, committed map and LRU |
| src/client.hpp, src/client.cpp, src/bench.cpp | Discovery, CLI and workload generator |
| compose.yaml, five.yaml | Independent client and peer networks and per-voter volumes |
| tests, scripts | GoogleTest, Python orchestration, PowerShell testing and confirmed cleanup |
| benchmarks/raw, docs/evidence | Measured trials and execution logs |
| docs, README.md, DEVELOPMENT_STATUS.md | Guides, architecture, limitations, runbook and phased development record |
| .github/workflows | CI definition with pinned checkout and artifact actions |

## Local evidence

| Area | Status | Observation |
|---|---|---|
| Release build and protobuf services | INTEGRATION TESTED | Multistage Ubuntu Docker build succeeded. [Default cluster](docs/evidence/smoke-default.txt) accepted the documented CLI sequence. |
| CTest | UNIT TESTED | [21/21](docs/evidence/startup-release.txt) passed including API stub, input, config, cache, state, WAL and consensus rules. |
| Formatting and scripts | IMPLEMENTED | [clang-format check](docs/evidence/startup-format.txt) passed. Python compileall passed. Destructive cleanup was not invoked. |
| Three voters | FAULT TESTED | [Live run](docs/evidence/startup-fault.txt) passed election, direct follower refusal, ordered writes, reads, delete, restarts, SIGKILL and minority isolation. |
| Five voters | INTEGRATION TESTED | [Smoke run](docs/evidence/startup-five.txt) elected node 3, completed PUT/GET/DELETE and converged through index 16. No five-voter chaos or benchmark claim. |
| Safety | FAULT TESTED | Distinct votes, stale terms, freshness, current-term commit and backtracking tested. A minority could neither acknowledge a write nor serve a committed GET. After reconnect its local suffix was replaced. |
| Storage | FAULT TESTED | Short tail recovery, CRC rejection, invalid metadata and a kill between proposal and commit passed. [Post-load reboot](docs/evidence/reboot.txt) killed all servers at committed index 35454, re-elected and read both known values. |
| LRU | UNIT TESTED | Recency, update, capacity, contention, deletion, eviction and miss refill passed. Live counters also observed in measurements. |
| AddressSanitizer | UNIT TESTED | [21/21](docs/evidence/startup-asan.txt) passed in Debug. |
| ThreadSanitizer | UNIT TESTED | [100 fresh processes](docs/evidence/startup-sweep.txt) passed all 21 tests each with no warnings. [CTest](docs/evidence/startup-tsan-ctest.txt) also passed 21/21. |
| Three-voter load | BENCHMARKED | 28,738 successful operations, no observed errors. Median mixed throughput 126.86 ops/s. [Details](docs/benchmark-results.md). |
| Leader loss | BENCHMARKED | 10/10 successful. Min 609, median 875, mean 845, p95 and max 1109 ms including orchestration. |
| GitHub Actions | FAULT TESTED | [Run 52776303662](https://github.com/aks171105/RaftKV/actions/runs/52776303662) passed on public revision ebcc018. Verified Docker build, formatting, 21/21 unit tests, live integration, fault suite and report upload. Sanitizer and five-node results are local. |

GitHub reported a Node.js 20 deprecation notice for the pinned checkout and artifact actions. The runner executed them under Node.js 24 successfully. This is separate from the C++ sanitizer reports.

## Boundaries and follow-up

Clients discover the leader and use a committed log position even for GET. No automatic replay after an ambiguous mutation, no exactly-once sessions. No snapshots, log compaction, dynamic membership, Byzantine defense or proof of linearizability. An isolated node can still think it leads. Safety relies on stable storage and honest members. The samples cover process crashes and network disconnection, not host power loss or malicious disk damage.

Containers publish no host ports. The local networks are trusted. RPCs lack authentication, TLS and authorization. No cloud resources, purchases, paid APIs or external databases were used. Incremental tool and service expenditure was INR 0. Existing hardware and electricity excluded.

All Compose projects were stopped without deleting volumes. Test images and build cache remain local. See README.md to restart.

## ThreadSanitizer investigation

The original [six reports](docs/evidence/tsan-retries.txt) all occurred in API.Stub, which constructs a real gRPC channel. The [packaged-library control](docs/evidence/tsan-packaged.txt) reproduced all six. The same unit executable was used for the comparison below. Its SHA-256 appears in the logs.

| Original reports in order | Reported operations | Investigation |
|---|---|---|
| 1 and 3 | Abseil GraphCycles::GetId | Graph access is guarded by deadlock_graph_mu, a spinlock implemented inside Abseil. |
| 5 and 6 | Abseil GraphCycles::RemoveNode | The same internal lock protects changes when objects are destroyed. |
| 2 | epoll_create1 against Epoll1Poller::DoEpollWait | Poller construction and handoff to the gRPC worker occur inside the event engine. |
| 4 | EventFdWakeupFd destruction against ConsumeWakeup | gRPC owns wakeup descriptors and coordinates poller shutdown and executor quiescence. |

The original build instrumented application code but loaded uninstrumented shared libraries. The detector intercepted memory and descriptor operations without seeing all the synchronization between them. An [Abseil-only experiment](docs/evidence/tsan-partial.txt) still reported two waiter accesses against allocation. This was an intermediate diagnostic run, not a pass.

The instrumented libraries removed the original six reports. Ten full iterations initially passed. An additional [end-to-end run](docs/evidence/tsan-futex.txt) then exposed a separate intermittent report between allocation of an Abseil thread identity and the first call to Waiter::Post. Switching to a condition variable still reported accesses against initialization. Strengthening only the memory order of fetch_add was also insufficient. Both experiments were discarded.

The [waiter fix](scripts/abseil-waiter.patch) publishes the initial zero with a release store. Post first loads with acquire, then increments with a compare-exchange loop. A failed exchange updates the expected count with acquire semantics. A successful exchange retains release semantics for the waiting thread. The old count still determines whether to wake a sleeping thread. This makes the initialization handoff explicit without adding a global lock. The project applies this change to the pinned Ubuntu Abseil source in Release, ASan and TSan builds. The Release test image and server runtime contained identical synchronization libraries (SHA-256 ded4c4119bf6aeb043b5cfa8ee9dbfe076d08dbfde81f2b1c51097fe3deedea4). No installed host libraries were changed.

The [revised workflow](docs/testing.md) instruments Ubuntu Abseil 20220623.1-3.1ubuntu3.2 and gRPC 1.51.1-4.1build5. The runner checks dynamic loader paths and TSan symbols for grpc++, grpc, gpr, Abseil synchronization and graph cycles. The comparison uses the same RaftKV unit binary. No test was excluded, no warning suppressed and no Raft algorithm changed. The results support missing synchronization visibility as the source of the original six warnings. They cannot establish the absence of races in other workloads.

## ThreadSanitizer startup verification

The earlier [startup failures](docs/evidence/tsan-startup.txt) were reproduced on the Docker Desktop WSL2 x86-64 VM with GCC 13.3, libtsan2 14.2.0-4ubuntu2~24.04.2 and glibc 2.39. ASLR remained enabled with randomize_va_space=2 and mmap_rnd_bits=32. The [baseline](docs/evidence/startup-before.txt) ran the previous binary directly 30 times. There were 17 passes, 12 unexpected mapping failures and one pre-test segmentation fault. The invalid addresses fall below GCC's high application range. The exact origin of the signal was not established independently.

The [new preflight](src/tsan_layout.cpp) checks the loader layout before TSan initialization and requests a fresh randomized layout only when needed. The script no longer parses or retries failures. See the [build and reproduction instructions](docs/testing.md).

- The [100-process sweep](docs/evidence/startup-sweep.txt) completed 2,100 test executions including API.Stub in every process. Zero mapping failures, crashes, test failures or sanitizer reports. The log retains the startup and result lines for each run.
- 35 processes accepted the first layout. The other 65 requested a total of 149 new layouts before initialization, with at most eight per process. The limit is 64. This is evidence for the tested environment, not a universal guarantee.
- A separate [negative control](docs/evidence/startup-race-control.txt) linked the same bootstrap and GCC runtime with a deliberately racy two-thread program. TSan reported the race and returned 66. The launcher stopped before the second requested process.
- The earlier clean [full suite](docs/evidence/tsan-complete.txt) and [30 iterations](docs/evidence/tsan-repeat.txt) remain historical evidence. Repetition inside one process does not exercise startup independently.

Sanitizers covered the unit executable. Distributed tests ran separately in Release. Performance numbers are retained from their original revision and predate the dependency and startup changes.
