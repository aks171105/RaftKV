# Development record

All work was local. The phase order below groups related changes that were built together. No remote actions were requested. Individual iterations used a reusable Docker build volume raftkv-build, then the multistage build. Test output lives in docs/evidence.

| Phase | Implementation and method | Executed checks and outcome |
|---|---|---|
| 1 | Dockerfile, CMakeLists.txt and kv.proto generate C++ bindings with protoc and link packaged gRPC, Zlib and GTest. | git --version, python --version, docker compose version, docker info, git init -b main, docker build -t raftkv-dev --target dev . succeeded after sandbox access to Docker and Git metadata was granted. API.Stub passed. |
| 2 | src/state.hpp implements map, list, splice and committed application. | CMake Release, Ninja and CTest in raftkv-dev passed 5/5 including the API smoke test. |
| 3 | src/wal.hpp appends synced change records and replays durable metadata. | cmake --build /b and ctest --test-dir /b --output-on-failure passed 11/11 including short tail and corruption. |
| 4 | kv.proto and src/server.cpp separate Store from Raft. | CMake generated both services. Live transport exercised in phase 8. |
| 5 | src/core.hpp and server implement persistent voting, timer, higher-term handling and worker RPCs. | Duplicate GoogleTest labels on one line fixed by clang-format. Vote and Split passed. |
| 6 | Per-follower progress, suffix repair, no-op and current-term rule in Core. | Two recovery fixtures initially used the wrong node identity. Corrected the fixtures, retained identity checks. Conflict and CurrentTerm passed. |
| 7 | src/client.hpp and client.cpp discover leaders and return committed results, including GET. | docker build --target test -t raftkv-test . and docker run --rm raftkv-test passed 17/17. |
| 8 | compose.yaml defines independent volumes, client network and static peer IPs. | docker compose -p raftkvtest up -d --build and ps showed three healthy servers and tools. Node 2 won term 1. |
| 9 | tests/unit.cpp and scripts/fault_test.py cover state, restart and eventual agreement. | python -u scripts/fault_test.py passed the integration stage. Debug builds in raftkv-dev used -DSAN=address and -DSAN=thread. ASan passed 17. Initial TSan startup failed on memory mapping. |
| 10 | SIGKILL and docker network disconnect affect only raftkvtest. | The same Python command passed crashes, minority isolation, divergent histories, healing, quorum loss, full restart and seed 3721. |
| 11 | src/bench.cpp and scripts/benchmark.py measure external service and native gRPC operations. | python -u scripts/benchmark.py failover throughput generated JSONL. See docs/benchmark-results.md. |
| 12 | Added CI, guides, audit, a second cluster size and more regression tests. | See PROJECT_AUDIT.md for final counts and exceptions. The sanitizer follow-up and hosted CI status are recorded in the audit. |

The local setup required no manual compiler installation. CI execution remains separate from the local checks. The fault scripts target only the test project. Use README instructions to restart any of the stopped projects.
