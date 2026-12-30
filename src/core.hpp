#pragma once
#include "wal.hpp"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>
namespace kv {
// Single writer under Node's mutex. Transport always uses copied messages.
struct Core {
  int id, n, leader = 0;
  string cluster, role = "FOLLOWER";
  Wal w;
  State state;
  Index applied = 0;
  uint32_t digest = 0;
  std::vector<Index> next, match;
  std::set<int> votes;
  std::map<std::pair<Index, Index>, std::optional<Result>> pending;
  Core(string path, string group, int self, int count, int capacity)
      : id(self), n(count), cluster(group), w(path, group + "#" + std::to_string(id), n),
        state(capacity), next(n + 1), match(n + 1) {
    apply();
    event("recovery");
  }
  void event(const string &msg) {
    std::cerr << "node=" << id << " role=" << role << " term=" << w.term << " commit=" << w.commit
              << " event=" << msg << "\n";
  }
  void apply() {
    while (applied < w.commit) {
      auto &e = w.log[++applied];
      digest = checksum(e.SerializeAsString(), digest);
      auto r = state.apply(e);
      if (pending.count({e.term(), applied}))
        pending[{e.term(), applied}] = r;
    }
  }
  void advance(Index i) {
    if (i > w.commit) {
      w.commit = i;
      w.save();
      apply();
      event("commit");
    }
  }
  void follow(Index t, int hint = 0) {
    if (t > w.term) {
      w.term = t;
      w.vote = 0;
      w.save();
    }
    if (role != "FOLLOWER" || leader != hint) {
      role = "FOLLOWER";
      leader = hint;
      event("follow");
    }
  }
  void campaign() {
    ++w.term;
    w.vote = id;
    w.save();
    leader = 0;
    votes = {id};
    role = "CANDIDATE";
    event("election");
  }
  Index append(const Command &c) {
    Entry e;
    e.set_index(w.log.size());
    e.set_term(w.term);
    *e.mutable_cmd() = c;
    w.log.push_back(e);
    w.save(e.index());
    match[id] = e.index();
    return e.index();
  }
  PeerRequest request(int peer) {
    PeerRequest q;
    q.set_id(id);
    q.set_cluster(cluster);
    q.set_term(w.term);
    auto prev = role == "LEADER" ? next[peer] - 1 : w.last();
    q.set_prev(prev);
    q.set_prev_term(w.log[prev].term());
    q.set_commit(w.commit);
    for (Index i = prev + 1; i <= w.last() && i <= prev + 16; i++)
      *q.add_entries() = w.log[i];
    return q;
  }
  bool vote(const PeerRequest &q) {
    if (q.term() > w.term)
      follow(q.term());
    auto tail = w.log.back().term();
    if (q.term() != w.term || (w.vote && w.vote != q.id()) || q.prev_term() < tail ||
        (q.prev_term() == tail && q.prev() < w.last()))
      return false;
    w.vote = q.id();
    w.save();
    return true;
  }
  bool receive(const PeerRequest &q) {
    if (q.term() < w.term)
      return false;
    follow(q.term(), q.id());
    if (q.prev() > w.last() || w.log[q.prev()].term() != q.prev_term() || q.entries_size() > 16)
      return false;
    Index end = q.prev(), prior = q.prev_term(), first = 0;
    for (auto &e : q.entries()) {
      if (e.index() != ++end || !e.term() || e.term() < prior || e.term() > q.term() ||
          (!valid(e.cmd()) && e.cmd().op() != "noop"))
        return false;
      prior = e.term();
      if (!first && (end > w.last() || w.log[end].term() != prior))
        first = end;
    }
    if (first) {
      if (first <= w.commit)
        return false;
      if (first <= w.last())
        event("conflict");
      w.log.resize(first);
      for (auto &e : q.entries())
        if (e.index() >= first)
          w.log.push_back(e);
      w.save(first);
    }
    // An unmatched local tail is never covered by this RPC.
    advance(std::min(end, q.commit()));
    return true;
  }
  void response(int peer, bool election, const PeerRequest &q, const Ack &a) {
    if (a.term() > w.term) {
      follow(a.term());
      return;
    }
    if (q.term() != w.term || a.term() != w.term)
      return;
    if (election) {
      if (role != "CANDIDATE" || !a.ok())
        return;
      votes.insert(peer);
      if (int(votes.size()) > n / 2) {
        role = "LEADER";
        leader = id;
        std::fill(next.begin(), next.end(), w.log.size());
        std::fill(match.begin(), match.end(), 0);
        Command c;
        c.set_op("noop");
        append(c);
        event("elected");
      }
      return;
    }
    if (role != "LEADER" || next[peer] != q.prev() + 1)
      return;
    if (!a.ok()) {
      next[peer] = std::max(match[peer] + 1, std::min(q.prev(), a.match() + 1));
      event("backtrack");
      return;
    }
    match[peer] = q.prev() + q.entries_size();
    next[peer] = match[peer] + 1;
    auto sorted = match;
    std::sort(sorted.begin(), sorted.end());
    auto majority = sorted[n - n / 2];
    if (majority > w.commit && w.log[majority].term() == w.term)
      advance(majority);
  }
};
} // namespace kv
