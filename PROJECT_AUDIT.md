# RaftKV local acceptance audit

Local implementation and measurements completed on the host date 2026-12-30. No remote repository or workflow was created or triggered. The full ThreadSanitizer run is unresolved.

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
| CTest | UNIT TESTED | [21/21](docs/evidence/finalunit.txt) passed including API stub, input, config, cache, state, WAL and consensus rules. |
| Formatting and scripts | IMPLEMENTED | [clang-format check](docs/evidence/format.txt) passed. Python compileall passed. Destructive cleanup was not invoked. |
| Three voters | FAULT TESTED | [Live run](docs/evidence/fault.txt) passed election, direct follower refusal, ordered writes, reads, delete, restarts, SIGKILL and minority isolation. |
| Five voters | INTEGRATION TESTED | [Smoke run](docs/evidence/five.txt) elected node 1, completed PUT/GET/DELETE and converged through index 4. No five-voter chaos or benchmark claim. |
| Safety | FAULT TESTED | Distinct votes, stale terms, freshness, current-term commit and backtracking tested. A minority could neither acknowledge a write nor serve a committed GET. After reconnect its local suffix was replaced. |
| Storage | FAULT TESTED | Short tail recovery, CRC rejection, invalid metadata and a kill between proposal and commit passed. [Post-load reboot](docs/evidence/reboot.txt) killed all servers at committed index 35454, re-elected and read both known values. |
| LRU | UNIT TESTED | Recency, update, capacity, contention, deletion, eviction and miss refill passed. Live counters also observed in measurements. |
| AddressSanitizer | UNIT TESTED | [21/21](docs/evidence/finaladdress.txt) passed in Debug. |
| ThreadSanitizer | BLOCKED | [Startup failures](docs/evidence/finalthread.txt) from address layout. A subsequent [full run](docs/evidence/tsan-retries.txt) completed every assertion but exited with six race warnings during API.Stub. Stacks involve packaged gRPC event engine and Abseil internals. Those libraries were not rebuilt with instrumentation. Real races versus instrumentation artifacts remain unresolved. No warnings suppressed. |
| Three-voter load | BENCHMARKED | 28,738 successful operations, no observed errors. Median mixed throughput 126.86 ops/s. [Details](docs/benchmark-results.md). |
| Leader loss | BENCHMARKED | 10/10 successful. Min 609, median 875, mean 845, p95 and max 1109 ms including orchestration. |
| GitHub Actions | NOT STARTED | Workflow implemented. Remote publication requires approval. No hosted result claimed. |

## Boundaries and follow-up

Clients discover the leader and use a committed log position even for GET. No automatic replay after an ambiguous mutation, no exactly-once sessions. No snapshots, log compaction, dynamic membership, Byzantine defense or proof of linearizability. An isolated node can still think it leads. Safety relies on stable storage and honest members. The samples cover process crashes and network disconnection, not host power loss or malicious disk damage.

Containers publish no host ports. The local networks are trusted. RPCs lack authentication, TLS and authorization. No cloud resources, purchases, paid APIs or external databases were used. Incremental tool and service expenditure was INR 0. Existing hardware and electricity excluded.

All Compose projects were stopped without deleting volumes. Test images and build cache remain local. See README.md to restart. Before claiming sanitizer cleanliness, reproduce the gRPC report with fully instrumented dependencies in a compatible runtime. If publication is approved later, inspect the actual workflow and update this audit.

### ThreadSanitizer isolation

The first [filtered attempt](docs/evidence/tsan-core.txt) experienced a mapping failure and a startup segmentation fault. The [repeat](docs/evidence/tsan-isolated.txt) retried startup failures without changing host protections. On attempt 8 all 20 tests outside API.Stub passed without reported races using --gtest_filter=-API.Stub. This narrows the observed warnings to the stub test. It does not clear the full run or exercise a live cluster under TSan. An optional host YAML parser was unavailable. CI syntax and hosted behavior remain unverified.
