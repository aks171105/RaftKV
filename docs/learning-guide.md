# Learning RaftKV by following one key

Start with the commands in the [README](../README.md). Open [the diagrams](architecture.md) alongside this guide. Inspect status before and after each operation. The example numbers below illustrate a possible execution.

## From a map to a distributed system

A key-value store is a dictionary. PUT color blue associates two strings. GET color retrieves blue. DELETE color removes it. In src/state.hpp, State::apply is a state machine, a function that starts with a known state and processes one command at a time. Give three copies the same ordered commands and each arrives at the same answer. Swapping DELETE and PUT changes that answer.

A distributed system uses separate computers or processes that exchange messages. Replication keeps copies so one crash need not lose the service. Copying independently can leave two writers disagreeing about the latest value. Consensus lets the replicas agree on an ordered history despite delays, message loss and restarts. Fault tolerance always depends on assumptions. Here processes can stop and return, but they do not lie, and their durable disks must survive.

## Pick a coordinator

Raft divides time into numbered terms, logical election rounds rather than seconds. Everyone starts as a follower, waiting for contact. Regular AppendEntries messages without entries are heartbeats. If the deadline expires, a follower becomes a candidate, advances the term, votes for itself and asks others for support with RequestVote. Each recipient persists its choice before replying. A candidate with enough support becomes leader and coordinates changes.

A quorum is the group needed to decide. For three voters any two form a majority. Write down AB, BC and AC. Every pair shares a voter. Two candidates cannot both win the same term because that shared voter could not support both. If A, B and C each vote for themselves, the split vote produces no winner. Independent random deadlines help one try again first. Inspect Core::campaign, vote and response in src/core.hpp.

A voter compares the candidate's last log term, then last index. This freshness rule matters because a fast candidate missing important history must not simply win by arriving first.

## Follow a command

Suppose A has already committed its election no-op at index 1. A receives PUT color blue, writes index 2 locally, and sends AppendEntries to B and C. It specifies index 1 and its term. Matching that pair gives a common history under the protocol. If B is behind, A moves nextIndex, the next position to send B, backwards and retries. matchIndex records the last position confirmed on B. A matching prefix can grow in batches.

Once A and B durably store the current-term entry, A can commit it. The commit index marks the safe prefix. Last applied marks how far the dictionary has processed it. Here application immediately follows the durable decision under one lock. C learns the decision from later messages. A GET becomes another command, say index 3. Its result is captured right there. A later DELETE cannot change that saved reply.

## Break communication

A network partition separates live processes. If A is alone it might still call itself leader. B and C can elect a higher-term leader, yet A cannot collect two acknowledgments. This prevents conflicting committed histories, the dangerous part of split brain. A rejoins by replacing any conflicting uncommitted suffix. In scripts/fault_test.py look at partition and compare the old last and commit numbers.

Consistency here means clients observe a coherent ordering. Linearizability would mean each operation appears to occur at one instant between invocation and response, respecting operations already completed. Replicated reads aim for this behavior. A formal proof or exhaustive history checker is outside these tests. Availability means being able to get a response satisfying the service contract. During a partition CAP rules out guaranteeing both every nonfailed side completes operations and strong single-copy consistency. This design sacrifices minority availability. CAP alone says little about latency, recovery time or performance when connected.

## Make state fast and durable

A hash map hashes a key to locate a bucket. A doubly linked list gives each element neighbors in both directions. Lru maps keys to list iterators. Accessing blue moves its entry to the front using splice. When full, inserting another key removes the tail, the least recently used entry. Each step touches a bounded number of list elements. Expected O(1) assumes ordinary hash distribution and bounded key sizes. The authoritative map survives cache eviction.

A write-ahead log records decisions before the server depends on them. Writing into the operating system cache is insufficient if a crash loses those buffers. fsync asks Linux to make writes durable. This implementation uses fdatasync for journal data and fsync for the directory. Recovery reads complete records, validates them and rebuilds the dictionary up to commit. Disk.TornTail and Disk.Checksum demonstrate why incomplete and damaged records require different treatment.

## Understand the moving parts

Protocol Buffers define the fields exchanged in kv.proto. CMake invokes protoc to generate C++ types and gRPC bindings. A remote procedure call lets a stub send a typed request to another process. Unlike a local function, it can time out after the other side has acted. Check the current state before deciding what to do after an uncertain write.

Multithreading lets a server handle independent work concurrently. Two threads changing the same map without coordination risk a data race. A mutex allows one thread at a time inside the protected region. A condition variable lets a waiting client release that lock and sleep until something changes. A deadlock occurs when each participant waits for a resource held by another. Keeping RPCs outside the lock and consistently acquiring the cache lock last avoids common cycles. Read Node::execute and peer in src/server.cpp.

Docker packages the Linux executable and libraries. Compose creates containers, networks and volumes together. All replicas here share one laptop. Docker isolates processes but cannot protect against loss of that laptop.

## Read the evidence

GoogleTest checks small rules with assertions in tests/unit.cpp. CTest runs and reports them. Integration tests send gRPC requests to real processes. Fault injection deliberately kills or disconnects replicas to test failure handling.

Throughput divides completed successful requests by elapsed seconds. Latency measures one request. A p95 of 50 ms in an example means at least 95 percent of the measured sample finished within 50 ms. Failover measures time between initiating a leader crash and seeing the first new-leader commit. Run python scripts/benchmark.py to summarize the raw trials, then explain why a 350 ms minimum election deadline cannot predict end-to-end recovery.
