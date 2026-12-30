#pragma once
#include "wal.hpp"
#include <set>
#include <sstream>
namespace kv {
inline string env(const char *key, string fallback) {
  auto v = getenv(key);
  return v ? v : fallback;
}
inline int number(string s, int min = 1, int max = 1000000) {
  size_t end;
  int v = std::stoi(s, &end);
  require(end == s.size() && v >= min && v <= max);
  return v;
}
inline std::vector<string> endpoints(string s) {
  std::istringstream in(s);
  string item;
  std::vector<string> out{""};
  std::set<string> unique;
  require(!s.empty() && s.back() != ',');
  while (std::getline(in, item, ',')) {
    auto colon = item.find(':');
    require(colon != string::npos && colon > 0 && unique.insert(item).second);
    number(item.substr(colon + 1), 1, 65535);
    out.push_back(item);
  }
  require(out.size() == 4 || out.size() == 6);
  return out;
}
struct Config {
  string peers = env("PEERS", "p1:6000,p2:6000,p3:6000"), path = env("DATA", "/data"),
         group = env("CLUSTER", "raftkv");
  std::vector<string> hosts = endpoints(peers);
  int n = hosts.size() - 1, id = number(env("ID", "0"), 1, n), low = number(env("LOW", "350")),
      high = number(env("HIGH", "650")), beat = number(env("BEAT", "70")),
      rpc = number(env("RPC", "150")), timeout = number(env("TIMEOUT", "1200")),
      capacity = number(env("CACHE", "128"), 0);
  string bind = env("BIND", "0.0.0.0:5000");
  void validate() const {
    require(!path.empty() && !group.empty() && group.size() < 100 && peers.size() < 1024 &&
            beat < low && low < high && rpc < low && id > 0 && id <= n);
  }
};
} // namespace kv
