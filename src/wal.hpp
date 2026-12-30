#pragma once
#include "state.hpp"
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <vector>
#include <zlib.h>
namespace kv {
using Index = uint64_t;
inline uint32_t checksum(const string &s, uint32_t start = 0) {
  return crc32(start, reinterpret_cast<const Bytef *>(s.data()), s.size());
}
inline void require(bool ok) {
  if (!ok)
    throw std::runtime_error("invalid configuration, WAL or disk failure");
}
struct File {
  int fd;
  explicit File(int f) : fd(f) { require(fd >= 0); }
  File(const File &) = delete;
  ~File() { close(fd); }
};
class Wal {
  File file;
  string identity;
  int members;
  static constexpr unsigned magic = 0x31564b52, limit = 2 << 20;
  struct Header {
    uint32_t version, length, inverse, crc;
  };
  size_t readPart(void *buf, size_t n) {
    size_t done = 0;
    while (done < n) {
      ssize_t got = read(file.fd, static_cast<char *>(buf) + done, n - done);
      if (got < 0 && errno == EINTR)
        continue;
      require(got >= 0);
      if (!got)
        break;
      done += got;
    }
    return done;
  }
  void writeAll(const void *buf, size_t n) {
    auto p = static_cast<const char *>(buf);
    while (n) {
      auto sent = write(file.fd, p, n);
      if (sent < 0 && errno == EINTR)
        continue;
      require(sent > 0);
      p += sent;
      n -= sent;
    }
  }
  void restore(const Record &r) {
    require(r.identity() == identity && r.term() >= term && r.vote() >= 0 && r.vote() <= members &&
            (r.term() != term || !vote || vote == r.vote()) && r.commit() >= commit);
    if (r.entries_size()) {
      auto first = r.entries(0).index();
      require(first > commit && first <= log.size());
      log.resize(first);
      for (auto &e : r.entries()) {
        require(e.index() == log.size() && e.term() && e.term() >= log.back().term() &&
                e.term() <= r.term() && (e.cmd().op() == "noop" || valid(e.cmd())));
        log.push_back(e);
      }
    }
    require(r.commit() < log.size());
    commit = r.commit();
    term = r.term();
    vote = r.vote();
  }

public:
  Index term = 0, commit = 0;
  int vote = 0;
  std::vector<Entry> log{Entry{}};
  Index last() const { return log.size() - 1; }
  Wal(string path, string id, int count)
      : file(open((path + "/raft.wal").c_str(), O_RDWR | O_CREAT | O_APPEND, 0600)), identity(id),
        members(count) {
    require(flock(file.fd, LOCK_EX | LOCK_NB) == 0);
    File dir(open(path.c_str(), O_DIRECTORY | O_RDONLY));
    require(fsync(dir.fd) == 0);
    off_t good = 0;
    while (true) {
      Header h{};
      auto size = readPart(&h, sizeof h);
      if (!size)
        break;
      if (size < sizeof h)
        break;
      require(h.version == magic && h.length && h.length <= limit && h.inverse == ~h.length);
      string bytes(h.length, 0);
      if (readPart(bytes.data(), bytes.size()) != bytes.size())
        break;
      Record r;
      require(checksum(bytes) == h.crc && r.ParseFromString(bytes));
      restore(r);
      good += sizeof h + bytes.size();
    }
    require(ftruncate(file.fd, good) == 0 && fdatasync(file.fd) == 0);
    if (!good)
      save();
  }
  // A complete frame replaces the suffix starting at its first entry.
  void save(Index first = 0) {
    Record r;
    r.set_identity(identity);
    r.set_term(term);
    r.set_vote(vote);
    r.set_commit(commit);
    if (first)
      for (Index i = first; i < log.size(); ++i)
        *r.add_entries() = log[i];
    auto bytes = r.SerializeAsString();
    require(bytes.size() <= limit);
    auto n = uint32_t(bytes.size());
    Header h{magic, n, ~n, checksum(bytes)};
    writeAll(&h, sizeof h);
    writeAll(bytes.data(), n);
    require(fdatasync(file.fd) == 0);
  }
};
} // namespace kv
