# RaftKV

A C++17 replicated key-value store for studying what happens to a write when a machine disappears. Three Linux containers elect a leader, persist commands and agree on their order over gRPC. A fourth container runs the CLI and native benchmark. All run locally on Docker Desktop. No external database or paid service is needed.

[Design and diagrams](docs/architecture.md) | [Learning guide](docs/learning-guide.md) | [Measurements](docs/benchmark-results.md) | [Audit](PROJECT_AUDIT.md) | [Interview practice](docs/interview-questions.md)

## Start in PowerShell

Use Docker Desktop with Linux containers, Git and Python 3.12. Run from the repository root. Docker builds GCC, Ninja, generated protobuf bindings, tests and executables using the packages listed in [the build inventory](docs/packages.tsv). The Ubuntu image digest is pinned in Dockerfile. The build applies a [waiter synchronization fix](scripts/abseil-waiter.patch) to Abseil 20220623.1-3.1ubuntu3.2. See [the sanitizer procedure](docs/testing.md) and [audit](PROJECT_AUDIT.md) for the matching gRPC build. Ubuntu package updates can change future builds.

~~~powershell
docker info
docker compose version
docker compose build
docker compose up -d --wait
docker compose ps
docker compose exec -T tools raftkv_client status
docker compose exec -T tools raftkv_client put example_key example_value
docker compose exec -T tools raftkv_client get example_key
docker compose exec -T tools raftkv_client delete example_key
docker compose logs --tail 20 n1
docker compose down
~~~

Wait for one LEADER and two FOLLOWER rows in the same term. Status skips unreachable nodes. Health checks only establish local RPC availability. A successful GET prints SUCCESS, the leader ID, the command index and value. Missing keys print KEY_NOT_FOUND and exit nonzero. CLI commands exit 2 on bad syntax. For direct routing add -e DIRECT=2 after exec. No host ports are required.

## How it works

* After a randomized timeout, a candidate syncs its term and vote, requests votes from eligible peers and needs a majority. A winner appends a no-op and sends periodic AppendEntries.
* A leader persists proposals before replication. A majority must durably store a current-term entry before the leader advances commit. The client receives success only after application.
* GET is a replicated command. Even a cache hit must wait for commitment. A hash map indexes a doubly linked LRU list. Committed PUT refreshes it and DELETE invalidates it.
* Every volume stores an independent, versioned, checksummed journal including votes, term, suffix changes and commit markers. A restart validates frames, restores the committed prefix and catches up from the leader.
* A timeout is ambiguous. The client retries discovery or explicit refusals. There is no session deduplication. A timed-out mutation could still take effect. Inspect state before deciding on another write.

## Tests and measurements

~~~powershell
docker build --target test -t raftkv-test .
docker run --rm raftkv-test
docker compose -p raftkvtest up -d --build --wait
python scripts/cluster.py
python scripts/fault_test.py --integration
python scripts/fault_test.py
python scripts/benchmark.py failover throughput
python scripts/benchmark.py
docker compose -p raftkvtest down
~~~

The test project uses dedicated volumes and server names. Its scripts kill containers and disconnect the test peer network. Run sequentially on an otherwise idle machine. The PowerShell wrapper ./scripts/test.ps1 combines build, unit and fault checks. See [testing](docs/testing.md) for options, sanitizer builds and failure recovery. The benchmark appends records. Preserve the original raw files when comparing versions.

## Optional five voters

~~~powershell
docker compose -f five.yaml up -d --build --wait
docker compose -f five.yaml exec -T tools raftkv_client status
docker compose -f five.yaml down
~~~

Use this as a separate cluster. Never change the voter set of an existing data directory. Both three-node projects use the same peer subnet, so stop one with down before starting the other.

## Settings and limits

Compose forwards LOW and HIGH (350 and 650 ms), BEAT (70 ms), RPC (150 ms), TIMEOUT (1200 ms) and CACHE (128 items). For example set $env:CACHE = '0' before up to disable caching. Server configuration in src/config.hpp also accepts ID, CLUSTER, DATA, PEERS and BIND. Client settings are CLIENTS, DIRECT and DEADLINE. PEERS and CLIENTS are comma-separated ordered host:port lists. Coordinate any address changes with the Compose network assignments and use fresh volumes for a different cluster.

This is an educational local service. No TLS, authentication, access control, log compaction, automatic disk repair or dynamic membership. A single host failure affects every node. Never publish the internal RPCs. The tests exercise specific failure histories and do not prove linearizability.

## Troubleshooting and cleanup

* Docker pipe unavailable or denied means Docker Desktop must be running and accessible from this shell. Check docker context show and docker info.
* For a subnet overlap, stop the other RaftKV project. Check docker network ls before choosing different subnets. Update the fault harness reconnect IP if changing test addressing.
* On no leader, inspect status, docker compose ps -a and logs for unavailable peers, mismatched IDs or storage errors. A majority is required even for reads.
* If startup rejects a WAL, stop the affected project, preserve the volume and investigate the data. Never clear a single member to bypass a storage error.
* Ordinary down preserves volumes. Only to erase an entire disposable cluster, use ./scripts/cleanup.ps1 -Project raftkvtest and type its exact confirmation. The script accepts raftkv or raftkv5 for the corresponding other projects. No global cleanup is necessary.

## Recorded results

On this laptop the three-voter Release build completed 28,738 measured gRPC operations without a reported failure. The 50/50 GET/PUT workload sustained a median 126.86 ops/s over three 20-second trials with four threads. Ten separate leader kills yielded 875 ms median observed service recovery. See [all workloads and caveats](docs/benchmark-results.md) and [resume evidence](docs/resume-evidence.md).
