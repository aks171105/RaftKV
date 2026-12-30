# Reproduction notes

Use the [PowerShell sequence](../README.md). Run Python normally with assertions enabled. Host dependencies are standard-library only. No Python gRPC package is required. Docker runs the release commands below internally.

~~~bash
cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build /build -j3
ctest --test-dir /build --output-on-failure
~~~

## Debug checks

~~~powershell
docker build --target test --build-arg TYPE=Debug --build-arg SAN=address -t raftkv-asan .
docker run --rm raftkv-asan /build/unit
docker build --target test --build-arg TYPE=Debug --build-arg SAN=thread -t raftkv-tsan .
docker run --rm raftkv-tsan /build/unit
docker run --rm raftkv-test sh -c 'clang-format --dry-run --Werror src/* tests/*'
~~~

These checks instrument project code. System gRPC libraries remain packaged binaries. Sanitizer support depends on the Docker VM and virtual memory layout.

## Failure matrix

| Probe | What must hold |
|---|---|
| Disk.Vote, Split, LogFreshness | One durable choice per term, distinct votes, fresh history |
| Disk.CurrentTerm, Conflict, BacktrackAndBatch | No premature commitment, heartbeat bounded by match, safe repair |
| Disk.TornTail, Checksum, Length, Identity, InvalidCommit | Trim short tail, reject corruption or inconsistent metadata |
| Disk.KillBetweenPersistenceSteps | SIGKILL after synced proposal leaves vote intact and suffix unapplied |
| State and Cache tests | Miss fill, recency, deletion, bounded size and concurrent access |
| integration | Direct follower refusal, repeated commands, restart and replicated state |
| crash | Follower catch-up and leader replacement after SIGKILL |
| partition | No minority success, divergent suffix, majority progress and convergence |
| faults | Quorum loss, all-node crash, pending suffix recovery, three seeded crashes |

The harness uses Docker CLI argument arrays. Named volumes survive docker kill. Polling compares a single leader, term, leader hints, last, commit, applied and the rolling CRC of applied entries. It also reads known keys. CRC is a diagnostic, not a proof of state equality. The partition removes the entire peer interface. Client traffic and local diagnosis stay available. This tests a full bidirectional cut, not packet reordering or asymmetric loss. Finally blocks reconnect and start affected nodes. If Python itself is interrupted, run docker compose -p raftkvtest down followed by up -d --wait with the same project. Do not add -v.

## Custom load

~~~powershell
docker compose -p raftkvtest exec -T -e THREADS=4 -e SECONDS_RUN=20 -e COUNT=0 -e KEYS=256 -e BYTES=128 -e READS=50 -e WARM=3 -e DEADLINE=1800 -e SEED=43 tools raftkv_bench
~~~

COUNT zero disables the count cap. Otherwise the first of time and count stops issuance. READS is a percentage, DEADLINE milliseconds. The single JSON output covers successful latency and request outcomes. The orchestration script also records workload parameters, git revision and counter deltas. Run it from a clean checkout whose image you just built. Summary groups by HEAD and workload. Each run retains prior rows, so compare only matching configurations.

## Five-voter check

With the five.yaml project running, execute python scripts/five_test.py. It writes and deletes the key five-test and waits for all five applied digests to agree. No five-node fault campaign is implied.
