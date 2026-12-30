#pragma once
#include "config.hpp"
#include "kv.grpc.pb.h"
#include <chrono>
#include <grpcpp/grpcpp.h>
#include <thread>
namespace kv {
using namespace std::chrono;
struct Client {
  std::vector<std::unique_ptr<Store::Stub>> nodes;
  int timeout, preferred = 1;
  explicit Client(int ms) : timeout(ms) {
    auto hosts = endpoints(env("CLIENTS", "n1:5000,n2:5000,n3:5000"));
    nodes.resize(hosts.size());
    for (size_t i = 1; i < hosts.size(); i++)
      nodes[i] = Store::NewStub(grpc::CreateChannel(hosts[i], grpc::InsecureChannelCredentials()));
  }
  bool info(int i, Info &out, int limit = 500) {
    grpc::ClientContext ctx;
    ctx.set_deadline(system_clock::now() + milliseconds(limit));
    return nodes.at(i)->GetClusterStatus(&ctx, Empty{}, &out).ok();
  }
  Result call(const Command &c, int direct = 0) {
    auto end = steady_clock::now() + milliseconds(timeout);
    Result r;
    int n = nodes.size() - 1;
    for (int step = 0; step < n * 3; step++) {
      auto left = duration_cast<milliseconds>(end - steady_clock::now());
      if (left.count() <= 0)
        break;
      int i = direct ? direct : (preferred - 1 + step) % n + 1;
      if (!direct) {
        Info s;
        if (!info(i, s, std::min<int>(200, left.count())) || s.role() != "LEADER") {
          if (step % n == n - 1)
            std::this_thread::sleep_for(milliseconds(50));
          continue;
        }
      }
      grpc::ClientContext ctx;
      ctx.set_deadline(
          system_clock::now() +
          std::max(milliseconds(0), duration_cast<milliseconds>(end - steady_clock::now())));
      auto &stub = nodes.at(i);
      auto status = c.op() == "get"   ? stub->Get(&ctx, c, &r)
                    : c.op() == "put" ? stub->Put(&ctx, c, &r)
                                      : stub->Delete(&ctx, c, &r);
      // Only an explicit refusal proves that a mutation was not proposed.
      if (!status.ok()) {
        r.set_code(grpc::StatusCode::DEADLINE_EXCEEDED == status.error_code()  ? "DEADLINE_EXCEEDED"
                   : status.error_code() == grpc::StatusCode::INVALID_ARGUMENT ? "INVALID_ARGUMENT"
                                                                               : "UNAVAILABLE");
        return r;
      }
      if (direct || r.code() != "NOT_LEADER") {
        preferred = i;
        return r;
      }
    }
    r.set_code("UNAVAILABLE");
    return r;
  }
};
} // namespace kv
