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
docker build --target dev -t raftkv-dev .
docker run --rm -v raftkv-tsan-build:/ts -v "${PWD}:/work:ro" -w /ts raftkv-dev sh /work/scripts/tsan.sh
docker run --rm raftkv-test sh -c 'clang-format --dry-run --Werror src/* tests/*'
~~~

### Why ThreadSanitizer has a separate build

The Release and ASan builds use packaged gRPC and a rebuilt Abseil synchronization library. All three builds use the same [waiter patch](../scripts/abseil-waiter.patch). Compiling just RaftKV with -DSAN=thread leaves the shared libraries that implement synchronization outside the detector. The TSan command runs [tsan.sh](../scripts/tsan.sh) inside the Ubuntu dev image. It verifies binary versions and obtains matching Abseil and gRPC sources from signed Ubuntu repositories. It applies the waiter patch and builds shared libraries with GCC and -fsanitize=thread, then runs the original GoogleTest binary with those libraries on its search path. Code generators, protobuf and unrelated system libraries remain packaged. The first build takes several minutes. Ninja caches work in the project-specific Docker volume. Use a fresh volume name when changing the base image or source pins.

[tsan-check.sh](../scripts/tsan-check.sh) checks the loader paths and instrumentation symbols before running all tests including API.Stub. The launcher stops at the first failed test process. Repeat all tests in one process with -e GTEST_REPEAT=30. To exercise startup itself, use fresh processes after the TSan build.

~~~powershell
docker run --rm -e TSAN_RUNS=100 -v raftkv-tsan-build:/ts -v "${PWD}:/work:ro" -w /ts raftkv-dev sh /work/scripts/tsan-check.sh
~~~

On this x86-64 Linux/glibc image the GCC TSan runtime expects shared objects in the high application range specified in [Mapping48AddressSpace](https://github.com/gcc-mirror/gcc/blob/releases/gcc-14.2.0/libsanitizer/tsan/tsan_platform.h#L66-L83). ASLR can put libraries below that range. The previous shell retry could only recognize an error after the process failed.

[tsan_layout.cpp](../src/tsan_layout.cpp) is a small ELF preinitializer linked before GCC's libtsan_preinit.o. It checks the dynamic loader's link map before TSan reserves shadow memory. If the addresses are incompatible it logs the decision and uses execve on /proc/self/exe with the original arguments and a new randomized layout. The environment carries a bounded attempt count. More than 64 re-execs or an unavailable loader map fails with exit 78. The high range check reserves 256 MiB below the lowest shared object for loader and early runtime allocations. This margin is a conservative choice. Review the mapping constants if upgrading the runtime.

Only the bootstrap object is built before sanitizer instrumentation is enabled. The project, test code and generated bindings keep -fsanitize=thread. Release and ASan use their existing link paths. ASLR, the original non-PIE executable setting, Docker privileges and warning behavior are unchanged. No test or sanitizer failure is retried.

TSan here covers the unit executable and its real channel creation and teardown. Network fault tests run separately against Release containers.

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
