// Linux x86-64, glibc, GCC 14 libtsan2. Runs before the sanitizer's own
// .preinit_array entry. No C++ runtime, allocations or intercepted libc calls.
#include <link.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
constexpr unsigned long highBegin = 0x7a0000000000UL;
constexpr unsigned long highEnd = 0x800000000000UL;

[[noreturn]] void fail() {
  constexpr char message[] = "RaftKV: cannot obtain a compatible randomized TSan layout\n";
  syscall(SYS_write, 2, message, sizeof(message) - 1);
  syscall(SYS_exit_group, 78);
  __builtin_unreachable();
}

bool compatible() {
  // GCC libsanitizer/tsan/tsan_platform.h, Mapping48AddressSpace.
  // The executable itself is non-PIE. Leave room below the lowest DSO
  // for anonymous loader mappings and early runtime allocations.
  for (auto *d = _DYNAMIC; d->d_tag != DT_NULL; ++d) {
    if (d->d_tag != DT_DEBUG)
      continue;
    auto *debug = reinterpret_cast<r_debug *>(d->d_un.d_ptr);
    if (!debug || !debug->r_map || !debug->r_map->l_next)
      fail();
    for (auto *m = debug->r_map->l_next; m; m = m->l_next)
      if (m->l_addr < highBegin + (256UL << 20) || m->l_addr >= highEnd)
        return false;
    return true;
  }
  fail();
}

void preflight(int, char **argv, char **env) {
  if (compatible())
    return;
  static constexpr char retry[] = "TSan preflight: requesting a fresh randomized layout\n";
  syscall(SYS_write, 2, retry, sizeof(retry) - 1);
  // Re-exec before any sanitizer or application code runs. Keep the same
  // arguments and a bounded counter across independently randomized execs.
  char counter[] = "RAFTKV_TSAN_LAYOUT=00";
  constexpr size_t pos = sizeof(counter) - 3;
  size_t n = 0;
  while (env[n])
    ++n;
  auto next = static_cast<char **>(__builtin_alloca((n + 2) * sizeof(char *)));
  size_t used = 0;
  unsigned attempts = 0;
  for (size_t i = 0; i < n; ++i) {
    size_t j = 0;
    while (j < pos && env[i][j] == counter[j])
      ++j;
    if (j != pos) {
      next[used++] = env[i];
      continue;
    }
    const char *v = env[i] + pos;
    if (v[0] < '0' || v[0] > '9' || v[1] < '0' || v[1] > '9' || v[2])
      fail();
    attempts = 10 * (v[0] - '0') + v[1] - '0';
  }
  if (++attempts > 64)
    fail();
  counter[pos] = '0' + attempts / 10;
  counter[pos + 1] = '0' + attempts % 10;
  next[used++] = counter;
  next[used] = nullptr;
  execve("/proc/self/exe", argv, next);
  fail();
}
__attribute__((section(".preinit_array"), used)) auto check = &preflight;
} // namespace
