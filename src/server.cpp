#include "config.hpp"
#include "core.hpp"
#include "kv.grpc.pb.h"
#include <condition_variable>
#include <csignal>
#include <grpcpp/grpcpp.h>
#include <random>
#include <thread>
namespace kv {
using namespace std::chrono;
using Clock = steady_clock;
using grpc::ServerContext;
using grpc::Status;
class Node final : public Raft::Service, public Store::Service {
  Config cfg;
  Core core;
  std::mutex mu;
  std::condition_variable cv;
  std::mt19937 rng{std::random_device{}()};
  Clock::time_point deadline;
  bool stopping = false;
  std::vector<std::thread> workers;
  void reset() {
    deadline =
        Clock::now() + milliseconds(std::uniform_int_distribution<int>(cfg.low, cfg.high)(rng));
  }
  void timer() {
    std::unique_lock lock(mu);
    while (!stopping) {
      if (core.role == "LEADER") {
        cv.wait(lock);
        continue;
      }
      if (Clock::now() >= deadline) {
        core.campaign();
        reset();
        cv.notify_all();
      }
      cv.wait_until(lock, Clock::time_point(deadline));
    }
  }
  void peer(int p) {
    grpc::ChannelArguments args;
    args.SetInt("grpc.initial_reconnect_backoff_ms", 100);
    args.SetInt("grpc.min_reconnect_backoff_ms", 100);
    args.SetInt("grpc.max_reconnect_backoff_ms", 300);
    auto stub = Raft::NewStub(
        grpc::CreateCustomChannel(cfg.hosts[p], grpc::InsecureChannelCredentials(), args));
    std::unique_lock lock(mu);
    Index voted = 0, term = 0, reported = 0;
    auto due = Clock::now();
    while (!stopping) {
      bool election = core.role == "CANDIDATE";
      if (core.role == "FOLLOWER" || (election && voted == core.w.term)) {
        cv.wait(lock);
        continue;
      }
      if (!election && term == core.w.term && core.next[p] > core.w.last() &&
          reported == core.w.commit && Clock::now() < due) {
        cv.wait_until(lock, due);
        continue;
      }
      auto q = core.request(p);
      if (election)
        voted = q.term();
      lock.unlock();
      grpc::ClientContext ctx;
      ctx.set_deadline(system_clock::now() + milliseconds(cfg.rpc));
      Ack a;
      auto status = election ? stub->RequestVote(&ctx, q, &a) : stub->AppendEntries(&ctx, q, &a);
      lock.lock();
      if (!status.ok()) {
        core.event("peer_unavailable");
        cv.wait_for(lock, milliseconds(cfg.beat),
                    [&] { return stopping || core.w.term != q.term(); });
        continue;
      }
      if (!election) {
        term = q.term();
        reported = q.commit();
        due = Clock::now() + milliseconds(cfg.beat);
      }
      core.response(p, election, q, a);
      cv.notify_all();
    }
  }
  Status handle(const PeerRequest &q, Ack *a, bool election) {
    std::lock_guard lock(mu);
    if (q.cluster() != core.cluster || q.id() < 1 || q.id() > cfg.n || q.id() == cfg.id ||
        !q.term())
      return {grpc::StatusCode::INVALID_ARGUMENT, "membership"};
    bool fresh = q.term() >= core.w.term;
    bool ok = election ? core.vote(q) : core.receive(q);
    if (election)
      core.event(ok ? "grant" : "deny");
    if (election ? ok : fresh)
      reset();
    a->set_term(core.w.term);
    a->set_ok(ok);
    a->set_match(ok ? q.prev() + q.entries_size() : core.w.last());
    cv.notify_all();
    return Status::OK;
  }
  Status execute(Command c, const char *op, Result *out) {
    c.set_op(op);
    if (!valid(c))
      return {grpc::StatusCode::INVALID_ARGUMENT, "invalid command"};
    std::unique_lock lock(mu);
    out->set_leader(core.leader);
    if (core.role != "LEADER" || stopping) {
      out->set_code("NOT_LEADER");
      return Status::OK;
    }
    auto term = core.w.term, index = core.append(c);
    auto ticket = std::make_pair(term, index);
    core.pending.emplace(ticket, std::nullopt);
    cv.notify_all();
    cv.wait_for(lock, milliseconds(cfg.timeout), [&] {
      return stopping || core.role != "LEADER" || core.w.term != term ||
             core.pending.at(ticket).has_value();
    });
    auto result = core.pending.extract(ticket);
    if (!result.mapped() || term != core.w.term) {
      core.event("unknown_result");
      return {grpc::StatusCode::DEADLINE_EXCEEDED, "outcome unknown"};
    }
    *out = *result.mapped();
    out->set_leader(cfg.id);
    core.event(out->code());
    return Status::OK;
  }

public:
  explicit Node(Config config)
      : cfg(config), core(cfg.path, cfg.group + "/" + cfg.peers, cfg.id, cfg.n, cfg.capacity) {
    reset();
  }
  void start() {
    workers.emplace_back(&Node::timer, this);
    for (int p = 1; p <= cfg.n; p++)
      if (p != cfg.id)
        workers.emplace_back(&Node::peer, this, p);
  }
  void stop() {
    {
      std::lock_guard lock(mu);
      stopping = true;
      cv.notify_all();
    }
    for (auto &t : workers)
      t.join();
  }
  Status RequestVote(ServerContext *, const PeerRequest *q, Ack *a) override {
    return handle(*q, a, true);
  }
  Status AppendEntries(ServerContext *, const PeerRequest *q, Ack *a) override {
    return handle(*q, a, false);
  }
  Status Put(ServerContext *, const Command *c, Result *r) override {
    return execute(*c, "put", r);
  }
  Status Get(ServerContext *, const Command *c, Result *r) override {
    return execute(*c, "get", r);
  }
  Status Delete(ServerContext *, const Command *c, Result *r) override {
    return execute(*c, "delete", r);
  }
  Status GetClusterStatus(ServerContext *, const Empty *, Info *r) override {
    std::lock_guard lock(mu);
    r->set_id(cfg.id);
    r->set_role(core.role);
    r->set_term(core.w.term);
    r->set_leader(core.leader);
    r->set_last(core.w.last());
    r->set_commit(core.w.commit);
    r->set_applied(core.applied);
    r->set_digest(core.digest);
    auto stats = core.state.stats();
    r->set_hits(stats.hits);
    r->set_misses(stats.misses);
    r->set_evictions(stats.evictions);
    r->set_storage("OK");
    return Status::OK;
  }
};
std::unique_ptr<grpc::Server> serve(string addr, grpc::Service *service) {
  grpc::ServerBuilder b;
  grpc::ResourceQuota quota;
  quota.SetMaxThreads(96);
  b.SetResourceQuota(quota);
  b.AddListeningPort(addr, grpc::InsecureServerCredentials());
  b.RegisterService(service);
  auto server = b.BuildAndStart();
  require(bool(server));
  return server;
}
} // namespace kv
int main() {
  using namespace kv;
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGTERM);
  sigaddset(&signals, SIGINT);
  pthread_sigmask(SIG_BLOCK, &signals, nullptr);
  Config c;
  c.validate();
  Node node(c);
  auto peer = serve(c.hosts[c.id], static_cast<Raft::Service *>(&node));
  auto api = serve(c.bind, static_cast<Store::Service *>(&node));
  node.start();
  int signal;
  sigwait(&signals, &signal);
  node.stop();
  api->Shutdown();
  peer->Shutdown();
}
