#include "kv.grpc.pb.h"
#include <grpcpp/grpcpp.h>
#include <gtest/gtest.h>
TEST(API, Stub) {
  EXPECT_TRUE(
      kv::Store::NewStub(grpc::CreateChannel("localhost:1", grpc::InsecureChannelCredentials())));
}
#include "state.hpp"
#include <thread>
using namespace kv;
TEST(Cache, Boundaries) {
  Lru zero(0);
  zero.put("a", "b");
  EXPECT_FALSE(zero.get("a"));
  Lru one(1);
  EXPECT_EQ(one.size(), 0u);
  one.put("a", "1");
  one.put("a", "2");
  EXPECT_EQ(one.get("a"), "2");
  one.put("b", "3");
  EXPECT_FALSE(one.get("a"));
  one.erase("b");
  EXPECT_EQ(one.size(), 0u);
}
TEST(Cache, Recency) {
  Lru l(2);
  l.put("a", "1");
  l.put("b", "2");
  l.get("a");
  l.put("c", "3");
  EXPECT_FALSE(l.get("b"));
  l.put("d", "4");
  EXPECT_FALSE(l.get("a"));
  EXPECT_EQ(l.stats().evictions, 2u);
  l.clear();
  EXPECT_EQ(l.size(), 0u);
}
TEST(Cache, Concurrent) {
  Lru l(10);
  auto run = [&] {
    for (int i = 0; i < 1000; i++) {
      auto k = std::to_string(i % 20);
      l.put(k, k);
      l.get(k);
    }
  };
  std::thread t(run);
  run();
  t.join();
  EXPECT_EQ(l.size(), 10u);
}
Entry entry(uint64_t i, uint64_t term, string op = "put", string v = "") {
  Entry e;
  e.set_index(i);
  e.set_term(term);
  auto c = e.mutable_cmd();
  c->set_op(op);
  c->set_key("x");
  c->set_value(v);
  return e;
}
TEST(State, Ordered) {
  State s(1);
  s.apply(entry(1, 1, "put", "1"));
  EXPECT_EQ(s.apply(entry(2, 1, "get")).value(), "1");
  s.apply(entry(3, 1, "put", "2"));
  EXPECT_EQ(s.apply(entry(4, 1, "get")).value(), "2");
  EXPECT_EQ(s.stats().hits, 2u);
  s.apply(entry(5, 1, "delete"));
  EXPECT_EQ(s.apply(entry(6, 1, "get")).code(), "KEY_NOT_FOUND");
}
#include "wal.hpp"
#include <filesystem>
#include <fstream>
struct Disk : testing::Test {
  char path[32] = "/tmp/raftkv-XXXXXX";
  string file;
  Disk() {
    require(mkdtemp(path) != nullptr);
    file = string(path) + "/raft.wal";
  }
  ~Disk() { std::filesystem::remove_all(path); }
  void seed() {
    Wal w(path, "test#1", 3);
    w.term = 1;
    w.vote = 2;
    w.log.push_back(entry(1, 1));
    w.save(1);
    w.commit = 1;
    w.save();
    w.log.push_back(entry(2, 1));
    w.save(2);
  }
  void corrupt(int pos) {
    std::fstream f(file);
    f.seekg(pos);
    int x = f.get();
    f.seekp(pos);
    f.put(x ^ 1);
  }
};
TEST_F(Disk, Recovery) {
  seed();
  Wal w(path, "test#1", 3);
  EXPECT_EQ(w.last(), 2u);
  EXPECT_EQ(w.commit, 1u);
  EXPECT_EQ(w.vote, 2);
  EXPECT_EQ(w.log[2].term(), 1u);
}
TEST_F(Disk, TornTail) {
  seed();
  std::filesystem::resize_file(file, std::filesystem::file_size(file) - 1);
  Wal w(path, "test#1", 3);
  EXPECT_EQ(w.last(), 1u);
  EXPECT_EQ(w.commit, 1u);
}
TEST_F(Disk, Length) {
  seed();
  corrupt(4);
  EXPECT_THROW(Wal(path, "test#1", 3), std::runtime_error);
}
TEST_F(Disk, Checksum) {
  seed();
  corrupt(17);
  EXPECT_THROW(Wal(path, "test#1", 3), std::runtime_error);
}
TEST_F(Disk, Identity) {
  seed();
  EXPECT_THROW(Wal(path, "other", 3), std::runtime_error);
}
TEST_F(Disk, InvalidCommit) {
  seed();
  {
    Wal w(path, "test#1", 3);
    w.commit = 3;
    w.save();
  }
  EXPECT_THROW(Wal(path, "test#1", 3), std::runtime_error);
}
#include "config.hpp"
#include "core.hpp"
PeerRequest request(Index t, int id = 2) {
  PeerRequest q;
  q.set_id(id);
  q.set_term(t);
  return q;
}
Ack ack(Index t, bool ok = true) {
  Ack a;
  a.set_term(t);
  a.set_ok(ok);
  return a;
}
TEST_F(Disk, Vote) {
  {
    Core c(path, "test", 1, 3, 1);
    EXPECT_EQ(c.role, "FOLLOWER");
    EXPECT_TRUE(c.vote(request(2)));
    EXPECT_TRUE(c.vote(request(2)));
    EXPECT_FALSE(c.vote(request(1)));
  }
  Core c(path, "test", 1, 3, 1);
  EXPECT_FALSE(c.vote(request(2, 3)));
  EXPECT_TRUE(c.vote(request(3, 3)));
}
TEST_F(Disk, Split) {
  Core c(path, "test", 1, 5, 1);
  c.campaign();
  EXPECT_EQ(c.w.vote, 1);
  auto q = c.request(2);
  c.response(2, true, q, ack(1));
  c.response(2, true, q, ack(1));
  EXPECT_EQ(c.role, "CANDIDATE");
  c.campaign();
  c.response(3, true, q, ack(1));
  EXPECT_EQ(c.role, "CANDIDATE");
  q = c.request(2);
  c.response(2, true, q, ack(2));
  c.response(4, true, q, ack(2));
  EXPECT_EQ(c.role, "LEADER");
  c.response(2, false, c.request(2), ack(3, false));
  EXPECT_EQ(c.role, "FOLLOWER");
}
TEST_F(Disk, Conflict) {
  seed();
  {
    Core c(path, "test", 1, 3, 1);
    EXPECT_EQ(c.applied, 1u);
    EXPECT_FALSE(c.vote(request(2)));
    auto q = request(2);
    q.set_prev(3);
    EXPECT_FALSE(c.receive(q));
    q.set_prev(1);
    EXPECT_FALSE(c.receive(q));
    q.set_prev_term(1);
    q.set_commit(2);
    EXPECT_TRUE(c.receive(q));
    EXPECT_EQ(c.applied, 1u);
    *q.add_entries() = entry(2, 2, "put", "winner");
    EXPECT_TRUE(c.receive(q));
    EXPECT_EQ(c.applied, 2u);
    EXPECT_FALSE(c.receive(request(1)));
    q.set_prev(0);
    q.set_prev_term(0);
    *q.mutable_entries(0) = entry(1, 2);
    EXPECT_FALSE(c.receive(q));
  }
  Core c(path, "test", 1, 3, 1);
  EXPECT_EQ(c.state.apply(entry(3, 2, "get")).value(), "winner");
}
TEST_F(Disk, CurrentTerm) {
  seed();
  Core c(path, "test", 1, 3, 1);
  c.campaign();
  c.response(2, true, c.request(2), ack(2));
  EXPECT_EQ(c.w.commit, 1u);
  auto q = c.request(2);
  q.clear_entries();
  c.response(2, false, q, ack(2));
  EXPECT_EQ(c.w.commit, 1u);
  c.response(2, false, c.request(2), ack(2));
  EXPECT_EQ(c.w.commit, 3u);
  c.response(3, false, c.request(3), ack(3, false));
  c.response(3, false, q, ack(2));
  EXPECT_EQ(c.match[3], 0u);
}
TEST(Config, Reject) {
  EXPECT_THROW(endpoints("a:1,a:1,c:1"), std::runtime_error);
  EXPECT_THROW(endpoints("a:1"), std::runtime_error);
  setenv("ID", "1", 1);
  Config c;
  c.id = 4;
  EXPECT_THROW(c.validate(), std::runtime_error);
  c.id = 1;
  c.low = 1;
  EXPECT_THROW(c.validate(), std::runtime_error);
  c.low = 350;
  c.path = "";
  EXPECT_THROW(c.validate(), std::runtime_error);
}
TEST(Input, Limits) {
  EXPECT_FALSE(valid(entry(1, 1, "put", string(65537, 'a')).cmd()));
  EXPECT_FALSE(valid(Command{}));
}
#include <sys/wait.h>

TEST_F(Disk, KillBetweenPersistenceSteps) {
  seed();
  int ready[2];
  ASSERT_EQ(pipe(ready), 0);
  pid_t pid = fork();
  ASSERT_GE(pid, 0);
  if (pid == 0) {
    close(ready[0]);
    Wal w(path, "test#1", 3);
    w.term = 2;
    w.vote = 3;
    w.save();
    w.log.push_back(entry(3, 2, "put", "uncommitted"));
    w.save(3);
    if (write(ready[1], "x", 1) != 1)
      _exit(2);
    for (;;)
      pause();
  }
  close(ready[1]);
  char marker;
  auto bytes = read(ready[0], &marker, 1);
  close(ready[0]);
  EXPECT_EQ(kill(pid, SIGKILL), 0);
  int status = 0;
  ASSERT_EQ(waitpid(pid, &status, 0), pid);
  ASSERT_EQ(bytes, 1);
  ASSERT_TRUE(WIFSIGNALED(status));
  EXPECT_EQ(WTERMSIG(status), SIGKILL);
  Core c(path, "test", 1, 3, 1);
  EXPECT_EQ(c.w.vote, 3);
  EXPECT_EQ(c.w.term, 2u);
  EXPECT_EQ(c.w.last(), 3u);
  EXPECT_EQ(c.applied, 1u);
  EXPECT_EQ(c.state.apply(entry(4, 2, "get")).value(), "");
}

TEST_F(Disk, BacktrackAndBatch) {
  seed();
  Core c(path, "test", 1, 3, 1);
  c.campaign();
  c.response(2, true, c.request(2), ack(2));
  auto first = c.request(2);
  EXPECT_EQ(first.prev(), 2u);
  c.response(2, false, first, ack(2, false));
  auto retry = c.request(2);
  EXPECT_EQ(retry.prev(), 0u);
  EXPECT_EQ(retry.entries_size(), 3);
  c.response(2, false, retry, ack(2));
  EXPECT_EQ(c.applied, 3u);
  auto heartbeat = c.request(2);
  EXPECT_EQ(heartbeat.entries_size(), 0);
  EXPECT_EQ(heartbeat.commit(), 3u);
  c.response(2, false, first, ack(2, false));
  EXPECT_EQ(c.next[2], 4u);
}

TEST_F(Disk, LogFreshness) {
  seed();
  Core c(path, "test", 1, 3, 1);
  auto q = request(2);
  q.set_prev(99);
  EXPECT_FALSE(c.vote(q));
  q.set_prev_term(1);
  q.set_prev(1);
  EXPECT_FALSE(c.vote(q));
  q.set_prev(2);
  EXPECT_TRUE(c.vote(q));
}

TEST(State, MissThenFill) {
  State s(1);
  s.apply(entry(1, 1, "put", "a"));
  auto other = entry(2, 1, "put", "b");
  other.mutable_cmd()->set_key("y");
  s.apply(other);
  EXPECT_EQ(s.apply(entry(3, 1, "get")).value(), "a");
  EXPECT_EQ(s.apply(entry(4, 1, "get")).value(), "a");
  EXPECT_EQ(s.stats().misses, 1u);
  EXPECT_EQ(s.stats().hits, 1u);
}
