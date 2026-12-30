#pragma once
#include "kv.pb.h"
#include <list>
#include <mutex>
#include <optional>
#include <unordered_map>
namespace kv {
using std::string;
struct Stats {
  size_t hits = 0, misses = 0, evictions = 0;
};
class Lru {
  using List = std::list<std::pair<string, string>>;
  List order;
  std::unordered_map<string, List::iterator> positions;
  size_t capacity;
  std::mutex mu;
  Stats counters;

public:
  explicit Lru(size_t n) : capacity(n) {}
  std::optional<string> get(const string &key) {
    std::lock_guard lock(mu);
    auto i = positions.find(key);
    if (i == positions.end()) {
      ++counters.misses;
      return {};
    }
    ++counters.hits;
    order.splice(order.begin(), order, i->second);
    return i->second->second;
  }
  void put(const string &key, const string &value) {
    std::lock_guard lock(mu);
    if (!capacity)
      return;
    auto i = positions.find(key);
    if (i != positions.end()) {
      i->second->second = value;
      order.splice(order.begin(), order, i->second);
      return;
    }
    order.emplace_front(key, value);
    positions.emplace(key, order.begin());
    if (order.size() > capacity) {
      positions.erase(order.back().first);
      order.pop_back();
      ++counters.evictions;
    }
  }
  void erase(const string &key) {
    std::lock_guard lock(mu);
    auto i = positions.find(key);
    if (i != positions.end()) {
      order.erase(i->second);
      positions.erase(i);
    }
  }
  void clear() {
    std::lock_guard lock(mu);
    order.clear();
    positions.clear();
  }
  size_t size() {
    std::lock_guard lock(mu);
    return order.size();
  }
  Stats stats() {
    std::lock_guard lock(mu);
    return counters;
  }
};
inline bool valid(const Command &c) {
  return !c.key().empty() && c.key().size() <= 256 && c.value().size() <= 65536 &&
         (c.op() == "put" || ((c.op() == "get" || c.op() == "delete") && c.value().empty())) &&
         c.client().size() <= 128 && c.request().size() <= 128;
}
// The consensus mutex serializes application, including cache maintenance.
class State {
  std::unordered_map<string, string> data;
  Lru cache;

public:
  explicit State(size_t n) : cache(n) {}
  Stats stats() { return cache.stats(); }
  Result apply(const Entry &e) {
    auto &c = e.cmd();
    auto &k = c.key();
    Result r;
    r.set_code("SUCCESS");
    r.set_index(e.index());
    if (c.op() == "put") {
      data[k] = c.value();
      cache.put(k, c.value());
    } else if (c.op() == "delete") {
      cache.erase(k);
      if (!data.erase(k))
        r.set_code("KEY_NOT_FOUND");
    } else if (c.op() == "get") {
      auto hit = cache.get(k);
      if (hit)
        r.set_value(*hit);
      else if (auto it = data.find(k); it != data.end()) {
        cache.put(k, it->second);
        r.set_value(it->second);
      } else
        r.set_code("KEY_NOT_FOUND");
    }
    return r;
  }
};
} // namespace kv
