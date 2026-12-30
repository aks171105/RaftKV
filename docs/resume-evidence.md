# Resume evidence

| Resume claim | Implementation | Test evidence | Actual result | Limitations |
|---|---|---|---|---|
| Implemented original Raft in C++17 | src/core.hpp, src/server.cpp, kv.proto | [Fault suite](evidence/fault.txt), [five voters](evidence/five.txt) | Three voters fault tested, five voters passed CRUD and convergence | Static voters on one host |
| Implemented an LRU | src/state.hpp | Cache and State tests, [trials](benchmark-results.md) | 100% GET hits for 16-key workload | No demonstrated throughput improvement |
| Implemented durable replay | src/wal.hpp | Disk tests and full crash | Acknowledged values readable after restart | Assumes synced volumes survive |
| Tested crashes and network partitions | scripts/fault_test.py | [Recorded run](evidence/fault.txt) | Minority last 22, commit 20, majority progressed and healed | Selected histories only |
| Measured distributed performance | src/bench.cpp and scripts/benchmark.py | [Raw](../benchmarks/raw) | 126.86 median mixed ops/s, 875 ms median recovery | Separate experiments on three nodes |

## Suggested wording

- Built a C++17/gRPC key-value store with Raft election and replication across three Docker nodes, a hash-map and doubly linked list LRU, and a synced write-ahead log for crash recovery.
- Tested leader and follower crashes, quorum loss and peer-network partitions. Measured 126.86 median ops/s across three 20-second 50/50 GET/PUT trials and 875 ms median service recovery across ten leader kills on one laptop.
