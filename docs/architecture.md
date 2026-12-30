# Design and invariants

The reference is [Ongaro and Ousterhout, extended Raft paper](https://raft.github.io/raft.pdf), especially Figure 2 and sections 5 and 8. This implementation covers fixed voters, log replication, elections and a conservative read protocol. Membership changes, snapshots, compacted indices, client session deduplication and ReadIndex are outside scope.

## 1. Processes

~~~mermaid
flowchart LR
  tools[CLI or native benchmark] -->|Store| A
  tools -->|Store| B
  tools -->|Store| C
  A <-->|Raft| B
  B <-->|Raft| C
  C <-->|Raft| A
  A --> V1[(data1)]
  B --> V2[(data2)]
  C --> V3[(data3)]
~~~

Compose starts one process per voter. IDs are one-based positions in PEERS and CLIENTS. All nodes must have the same ordered membership and cluster ID. Peer requests check that identity. Each WAL also binds the local ID. Changing a live configuration or cloning a volume is unsafe. Peer sockets bind only the private IP. Store binds all container interfaces. No ports are published.

## 2. Roles

~~~mermaid
stateDiagram-v2
  [*] --> Follower
  Follower --> Candidate: election deadline
  Candidate --> Candidate: split vote and new timeout
  Candidate --> Leader: majority
  Candidate --> Follower: valid leader or higher term
  Leader --> Follower: higher term
~~~

## 3. Election

~~~mermaid
sequenceDiagram
  participant A
  participant B
  participant C
  A->>A: sync term and self vote
  A->>B: RequestVote with last term and index
  A->>C: RequestVote
  B->>B: verify freshness and sync vote
  B-->>A: granted
  A->>A: leader with two votes, append no-op
~~~

In src/core.hpp, vote compares last term first, then index. A repeated request for the same candidate is safe. An election requires intersecting majorities, and each member can vote for only one candidate per term. The leader only appends. A newly elected leader's no-op can establish commitment of prior terms. A stale leader may still believe it leads until it learns a higher term.

## 4. Replication

~~~mermaid
sequenceDiagram
  participant L as Leader
  participant F as Follower
  L->>F: AppendEntries with previous index and term
  F-->>L: mismatch with local last index
  L->>F: earlier prefix and up to 16 entries
  F->>F: persist replacement suffix
  F-->>L: success
  L->>L: update match and next
  L->>F: empty heartbeat with commit
~~~

The sentinel at position zero has term zero. Real entries start at one. Matching index and term identify a shared prefix under Raft's non-Byzantine assumptions. Only the first conflicting uncommitted entry and its suffix can be replaced. A matching short batch cannot commit a longer local tail. See Disk.Conflict and Disk.CurrentTerm.

## 5. Commitment

~~~mermaid
flowchart TD
  A[Leader syncs entry] --> B[Collect durable match indices]
  B --> C{Majority index in current term?}
  C -->|Yes| D[Sync commit marker]
  C -->|No| B
  D --> E[Apply prefix in order]
  E --> F[Reply]
~~~

For N voters the threshold is floor(N/2)+1. Sorting the match vector including unused slot zero selects the quorum position. A previous-term entry on two replicas alone could still be overwritten by a candidate with a newer last term. Counting a current-term entry and the election freshness test protect committed history across elections. Applying only that history in order preserves state machine agreement. These are design invariants and sampled tests, not a proof.

## 6. Cache

~~~mermaid
flowchart LR
  H[Hash map] -->|iterator for b| B
  H -->|iterator for a| A
  B[MRU b] <--> A[LRU a]
  A -->|overflow| X[Evict]
~~~

src/state.hpp keeps the map and list in lockstep. Splice preserves iterators. PUT writes through to the cache, DELETE removes and GET promotes a hit or fills from the authoritative map. Capacity zero disables inserts. Hash lookup is expected constant time in the entry count. Hashing and copying strings still cost bytes. Replaying reads also reconstructs recency. A second in-memory map may add overhead. Hits alone do not establish a speedup.

## 7. Storage

~~~mermaid
flowchart TD
  R[Metadata and optional entries] --> W[Append frame]
  W --> S[fdatasync]
  S --> Ack
  Boot --> Check{Complete frame?}
  Check -->|short final write| Trim[Trim to previous boundary and sync]
  Check -->|yes| Validate{Checksum and invariants}
  Validate -->|bad| Stop
  Validate -->|good| Recover[Restore metadata and suffix]
  Recover --> Check
  Trim --> Replay[Apply committed prefix only]
~~~

src/wal.hpp uses a single exclusively locked raft.wal per directory. Version one uses four native little-endian uint32 fields on x86-64, magic 0x31564b52, payload length, bitwise complement and zlib CRC32 of the payload. A bounded payload (2 MiB maximum) is a protobuf Record with identity, term, vote, commit and zero or more indexed entries. The first entry replaces the suffix from that position. No existing durable suffix is edited in place. A new commit marker follows durable entries. File creation syncs the directory. Recovery validates terms, votes, indices and commitment bounds. Errors throw and terminate startup or service. No fallback to volatile acknowledgments.

The crash model assumes successful syncs survive and interrupted appends leave at most a short tail. CRC cannot authenticate records or detect deletion of whole trailing frames. Loss of a volume or arbitrary truncation of previously synced bytes needs operator recovery. Never reset a voter to an empty history in a live cluster. Disk and memory grow with commands including reads. Replay is linear in journal bytes.

## 8. Failover

~~~mermaid
sequenceDiagram
  participant P as Probe
  participant A
  participant B
  participant C
  P->>A: successful preflight
  P->>A: Docker SIGKILL
  B->>C: campaign
  C-->>B: vote
  P->>B: discover and PUT
  B->>C: replicate
  C-->>B: durable
  B-->>P: committed
~~~

## 9. Partition

~~~mermaid
flowchart LR
  A[Old leader] -. peer link removed .-> B
  A -. peer link removed .-> C
  B <-->|quorum| C
  A -->|heal and reconcile| B
~~~

The harness disconnects only the old leader's peers interface, disrupting both directions while tools stays on clients. Reconnecting restores its original IP. A minority may store proposals locally but cannot answer a new committed read or write. Timeouts leave outcomes unknown, including writes later committed after healing.

## 10. Client lifecycle

~~~mermaid
flowchart LR
  Discover --> Submit
  Submit -->|NOT_LEADER| Discover
  Submit -->|accepted| Log
  Log --> Quorum --> Apply --> Return
  Submit -->|transport failure| Unknown
~~~

kv.proto defines Store.Put, Get, Delete and GetClusterStatus separately from Raft. Keys are 1 through 256 bytes, values up to 65536 bytes. Optional client and request labels up to 128 bytes are informational. Missing keys return KEY_NOT_FOUND and an applied index. A follower replies NOT_LEADER with a hint or zero. The CLI polls status for up to three rounds, probing preferred node first. An invalid command returns gRPC INVALID_ARGUMENT. A lost response, deadline or transport failure may hide a committed operation. No automatic mutation resubmission after ambiguity. A second manual PUT is a new operation and can overwrite intervening changes.

A GET occupies its own log position. The apply path captures the value there, before any later command. This trades an extra quorum round and durable writes for a clear ordering point. Status is only a local diagnostic. Neither the leader flag nor a cache hit establishes freshness.

## Concurrency

src/server.cpp runs separate bounded gRPC servers, a steady-clock election timer and one serial outbound worker per peer. The Node mutex protects Core, WAL, state, deadlines and pending results. Acquire cache lock only inside that order. Disk sync can stall the critical section. RPCs use copies outside the lock and bounded deadlines. Each returning worker checks term, role and replication position. Waiters release the mutex and use a condition variable with tickets keyed by term and index. Application runs synchronously under the lock, so requests cannot race ahead of replay. SIGTERM and SIGINT wake workers and join them before server shutdown.
