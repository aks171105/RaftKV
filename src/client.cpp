#include "client.hpp"
#include <iostream>
using namespace kv;
int main(int argc, char **argv) try {
  Client client(number(env("DEADLINE", "1800")));
  string op = argc > 1 ? argv[1] : "";
  if (op == "status") {
    int count = 0;
    for (int i = 1; i < int(client.nodes.size()); ++i) {
      if (argc > 2 && i != number(argv[2]))
        continue;
      Info s;
      if (!client.info(i, s))
        continue;
      ++count;
      std::cout << "{\"id\":" << i << ",\"role\":\"" << s.role() << "\",\"term\":" << s.term()
                << ",\"leader\":" << s.leader() << ",\"last\":" << s.last()
                << ",\"commit\":" << s.commit() << ",\"applied\":" << s.applied()
                << ",\"digest\":" << s.digest() << ",\"hits\":" << s.hits()
                << ",\"misses\":" << s.misses() << ",\"evictions\":" << s.evictions()
                << ",\"storage\":\"" << s.storage() << "\"}\n";
    }
    return count ? 0 : 1;
  }
  if (!((op == "put" && argc == 4) || ((op == "get" || op == "delete") && argc == 3)))
    return 2;
  Command c;
  c.set_op(op);
  c.set_key(argv[2]);
  if (argc == 4)
    c.set_value(argv[3]);
  auto r = client.call(c, number(env("DIRECT", "0"), 0, client.nodes.size() - 1));
  std::cout << r.code() << " leader=" << r.leader() << " index=" << r.index()
            << " value=" << r.value() << "\n";
  return r.code() == "SUCCESS" ? 0 : 1;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 2;
}
