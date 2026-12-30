# RaftKV interview practice

## Foundations

Review src/state.hpp, kv.proto, compose.yaml and State.Ordered.

1. **What problem does RaftKV solve?** It orders reads and changes to a replicated dictionary across independent processes.

2. **What is a key?** A byte sequence of length 1 to 256 identifying a value.

3. **Can values be empty?** Yes. An empty successful value differs from KEY_NOT_FOUND.

4. **What happens on overwrite?** Applying PUT replaces both the map value and cached copy.

5. **What does deleting a missing key do?** It returns KEY_NOT_FOUND at its committed index.

6. **Why replicate a GET?** Its position orders the result against writes even if leadership changes.

7. **How many replicas run by default?** Three server containers with independent volumes.

8. **Is tools a fourth voter?** No. It runs client processes on the client network.

9. **Why use gRPC?** It supplies typed network calls, generated stubs, concurrency and deadlines.

10. **What defines the wire format?** Protocol Buffer messages in kv.proto.

11. **Which service handles clients?** Store exposes Put, Get, Delete and GetClusterStatus.

12. **Which service handles consensus?** Raft exposes RequestVote and AppendEntries.

13. **What does status guarantee?** It describes one local snapshot under the mutex. It cannot certify quorum.

14. **How are IDs assigned?** The one-based position in the shared ordered endpoints defines a voter.

15. **Can a follower mutate on a client request?** It refuses the request with NOT_LEADER.

16. **Why return a leader hint?** It tells callers where to look next, although the hint may be stale.

17. **Does the CLI retry every failure?** It retries discovery and explicit refusals only.

18. **Does a deadline prove failure?** No. The server may already have committed.

19. **Are request IDs deduplicated?** No. Optional labels travel with commands but have no session semantics.

20. **Why can a repeated PUT be dangerous?** It may overwrite an intervening write even when the payload is identical.

## Election mechanics

Review src/core.hpp, src/server.cpp, Disk.Vote, Disk.LogFreshness and Disk.Split.

21. **Why use Raft?** Its explicit leader, election and replication rules make protocol state observable in a small implementation.

22. **Which role starts on boot?** Follower, even if the node previously led.

23. **What is a term?** A persistent logical round that orders election attempts.

24. **Can a term have no leader?** Yes. Split votes may prevent a majority.

25. **When does a candidate emerge?** When a nonleader's randomized steady-clock deadline passes.

26. **Why random deadlines?** They reduce simultaneous campaigns after a common interruption.

27. **What is persisted before campaigning?** The incremented term and self vote.

28. **Why self-vote?** The candidate is a voter and uses its one vote to support its own campaign.

29. **What stops duplicate votes counting twice?** A set of supporting peer IDs.

30. **Can a duplicate RequestVote be accepted?** Yes for the same eligible candidate in the same term.

31. **Why persist votedFor?** Otherwise a restart could allow two different votes in one term.

32. **How is a stale candidate detected?** Compare final log terms first, then lengths for equal terms.

33. **Can a longer log lose?** Yes when its last term is older.

34. **What happens on higher term observation?** Persist the newer term, clear the earlier vote and follow.

35. **How many votes suffice for five?** Three, including the candidate.

36. **Can two leaders win the same term?** Intersecting majorities and persistent single votes exclude it under the failure model.

37. **Can two nodes think they lead?** Yes in different terms during a partition.

38. **Does an isolated leader resign automatically?** No. It cannot commit new entries without peers.

39. **What resets the election timer?** Campaigning, granting a vote or receiving current or newer leader contact.

40. **Why use steady_clock?** Election deadlines should track elapsed time independent of wall-clock adjustments.

## Replication and safety

Review src/core.hpp, Disk.CurrentTerm, Disk.BacktrackAndBatch and Disk.Conflict.

41. **What is index zero?** A synthetic base entry with term zero.

42. **What is a heartbeat?** AppendEntries carrying no new entries.

43. **Can heartbeats advance commit?** Yes through their confirmed previous position.

44. **Why include the previous term?** An equal index alone cannot establish matching history.

45. **What if the previous index is missing?** Reject and report the local tail for backtracking.

46. **What does nextIndex mean?** The first entry a leader intends to send that peer.

47. **What does matchIndex mean?** The highest confirmed replicated position for that peer in this leadership.

48. **Why reset match on election?** Earlier knowledge cannot be blindly reused as current acknowledgments.

49. **How many entries fit in a batch?** Core::request caps a batch at sixteen.

50. **How is a diverging suffix repaired?** Replace from the first differing term beyond commit and persist the replacement frame.

51. **Does a shorter matching message trim the tail?** No. A matching prefix is insufficient reason to delete later entries.

52. **Can a leader overwrite its own log while leading?** Its local proposal path only appends.

53. **What protects committed entries during repair?** A conflict at or before the commit marker is rejected.

54. **How is the quorum index found?** Sort durable match positions and select the majority-th largest.

55. **Why require a current-term entry?** A prior-term majority copy alone could still be replaced after a different election.

56. **Why append a no-op?** It provides a current-term commitment point even without user writes.

57. **How does leader completeness arise?** Quorum intersection, log freshness and the current-term rule protect earlier committed entries.

58. **How does application preserve order?** The applied counter advances one index at a time up to commit.

59. **Why ignore stale responses?** They describe a different term, role or send position.

60. **Why limit follower commit to the matched batch?** Its remaining local suffix could conflict with the leader.

## Storage and concurrency

Review src/wal.hpp, src/state.hpp, src/server.cpp, Disk.Recovery and Cache.Concurrent.

61. **What is the WAL?** An append-only file of checksummed metadata and log changes.

62. **What is stored beside commands?** Cluster identity, node identity, current term, vote and committed index.

63. **What bounds allocation?** The frame length is validated against its complement and a 2 MiB ceiling.

64. **How are damaged payloads detected?** Compare CRC32 before parsing and validating the Record.

65. **What happens to a short final frame?** Recovery trims to the last complete boundary and syncs.

66. **Can CRC detect removal of complete records?** No. Durable storage must retain previously synced history.

67. **Why call fdatasync?** To persist journal contents before Raft depends on them.

68. **Why sync the directory?** To persist creation of the journal name.

69. **How is concurrent WAL ownership prevented?** A nonblocking exclusive flock rejects another writer.

70. **Why logical suffix replacement?** One new frame avoids an in-place rewrite of the committed prefix.

71. **What is replayed into State?** Only entries through the recovered commit marker.

72. **What does the cache map hold?** Iterators into a doubly linked list of key-value pairs.

73. **Why splice on hit?** It moves the item to the front without invalidating its iterator.

74. **How is the victim selected?** The list tail is the least recently used entry.

75. **What is cache operation complexity?** Expected constant time in entry count for bounded keys and values.

76. **What happens at capacity zero?** No inserts, so reads fall through to the backing dictionary.

77. **Where is consensus serialized?** Node's mutex covers Core, disk changes and state application.

78. **Why unlock before an RPC?** Waiting for a remote node under lock can block incoming calls and elections.

79. **Why a condition variable?** It releases the mutex while a caller waits for application or leadership change.

80. **Why key pending results by term and index?** Another leader can reuse an uncommitted position for a different command.

## Experiments and limitations

Review scripts/fault_test.py, scripts/benchmark.py, src/bench.cpp and docs/benchmark-results.md.

81. **How is health distinguished from readiness?** Health checks local status. Stable readiness requires one leader and matching applied prefixes.

82. **How is a leader chosen for a fault?** Poll real status and identify the current LEADER.

83. **How is a crash injected?** Docker kill sends SIGKILL to the selected server.

84. **How is a partition created?** Disconnect its private peers interface while retaining client access.

85. **How do you know a proposal reached the minority?** Its last index rises while commit remains fixed and the request times out.

86. **How is recovery checked?** Compare applied indices and rolling digests, then read known values.

87. **Is the digest a proof?** No. CRC collisions are possible and tests sample particular executions.

88. **How do you test total restart?** Kill all three, restart the same volumes, wait for convergence and read two keys.

89. **What random seed drives crash choices?** The fault harness uses 3721.

90. **What counts toward throughput?** Completed successful client calls including value checks on reads.

91. **Why warm up?** Connection establishment and initial cache population can skew a short trial.

92. **How are tails reported?** Successful latencies use nearest-rank median, p95, p99 and maximum.

93. **How many failovers were measured?** Ten local leader kills in the recorded run.

94. **What starts the failover clock?** The host monotonic timestamp immediately before issuing Docker kill.

95. **What stops it?** Completion of a successful probe PUT through a different verified leader.

96. **Why can kill time exceed recovery time?** The probe runs concurrently and Docker may finish reporting after service returns.

97. **Is the fastest result representative?** No. The report uses the median across trials.

98. **Why does this cluster share a failure domain?** All containers depend on one laptop and Docker VM.

99. **What limits long runs?** The in-memory replicated log, journal and replay time grow without compaction.

100. **What would production require?** Authenticated transport, authorization, operational recovery, snapshots, stronger testing and independent failure domains.
