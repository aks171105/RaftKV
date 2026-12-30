#include "client.hpp"
#include <algorithm>
#include <atomic>
#include <iostream>
#include <mutex>
#include <random>
using namespace kv;
using Clock = steady_clock;
struct Sample {
  std::vector<double> latency;
  long failures = 0, timeouts = 0;
};
int main() try {
  int threads = number(env("THREADS", "4"), 1, 48), secondsToRun = number(env("SECONDS_RUN", "30")),
      keys = number(env("KEYS", "256")), bytes = number(env("BYTES", "128"), 1, 65536),
      reads = number(env("READS", "50"), 0, 100), seed = number(env("SEED", "42")),
      warm = number(env("WARM", "5"), 0), ms = number(env("DEADLINE", "1800")),
      count = number(env("COUNT", "0"), 0, 100000000);
  string value(bytes, 'v');
  Client loader(ms);
  Command c;
  c.set_op("put");
  c.set_value(value);
  for (int i = 0; i < keys; i++) {
    c.set_key("bench" + std::to_string(i));
    if (loader.call(c).code() != "SUCCESS")
      throw std::runtime_error("preload failed");
  }
  std::vector<Sample> samples(threads);
  std::vector<std::thread> pool;
  std::atomic<int> issued{0};
  auto begin = Clock::now() + seconds(warm), end = begin + seconds(secondsToRun);
  for (int t = 0; t < threads; t++)
    pool.emplace_back([&, t] {
      Client client(ms);
      std::mt19937 rng(seed + t);
      auto &sample = samples[t];
      while (Clock::now() < end) {
        bool read = int(rng() % 100) < reads;
        Command q;
        q.set_op(read ? "get" : "put");
        q.set_key("bench" + std::to_string(rng() % keys));
        if (!read)
          q.set_value(value);
        auto start = Clock::now();
        if (start >= begin && count && issued++ >= count)
          break;
        auto r = client.call(q);
        auto stop = Clock::now();
        if (start < begin)
          continue;
        if (r.code() == "SUCCESS" && (!read || r.value() == value))
          sample.latency.push_back(duration<double, std::milli>(stop - start).count());
        else {
          ++sample.failures;
          if (r.code() == "DEADLINE_EXCEEDED")
            ++sample.timeouts;
        }
      }
    });
  for (auto &thread : pool)
    thread.join();
  double elapsed = duration<double>(Clock::now() - begin).count();
  Sample total;
  for (auto &sample : samples) {
    total.failures += sample.failures;
    total.timeouts += sample.timeouts;
    total.latency.insert(total.latency.end(), sample.latency.begin(), sample.latency.end());
  }
  auto &lat = total.latency;
  std::sort(lat.begin(), lat.end());
  auto p = [&](double q) { return lat.empty() ? 0. : lat[size_t(std::ceil(q * lat.size())) - 1]; };
  auto attempts = lat.size() + total.failures;
  std::cout << "{\"attempted\":" << attempts << ",\"success\":" << lat.size()
            << ",\"failed\":" << total.failures << ",\"timeouts\":" << total.timeouts
            << ",\"seconds\":" << elapsed << ",\"ops\":" << lat.size() / elapsed
            << ",\"error_rate\":" << double(total.failures) / std::max<size_t>(1, attempts)
            << ",\"median_ms\":" << p(.5) << ",\"p95_ms\":" << p(.95) << ",\"p99_ms\":" << p(.99)
            << ",\"max_ms\":" << p(1) << "}\n";
  return attempts ? 0 : 1;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 2;
}
