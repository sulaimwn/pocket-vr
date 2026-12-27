// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/old_rules.h"

#include <cstdio>
#include <utility>

namespace flat::phone {
std::string openssl_capabilities(unsigned long has) {
  constexpr unsigned long kSigned = 1UL << 30;  // HWCAP_PACA
  if (!(has & kSigned)) return {};
  unsigned out = 0;  // the kernel's place for each and OpenSSL's: AES, PMULL, SHA1, SHA256, SHA512
  for (const auto& [theirs, own] : {std::pair{3, 2}, {4, 5}, {5, 3}, {6, 4}, {21, 6}})
    if (has & (1UL << theirs)) out |= 1U << own;
  char text[16];
  std::snprintf(text, sizeof(text), "0x%x", out);
  return text;
}
}  // namespace flat::phone

#if defined(__ANDROID__) && defined(__LP64__) && FLAT_LAB
#include <pthread.h>
#include <semaphore.h>
#include <sys/auxv.h>
#include <sys/uio.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <type_traits>
#include <vector>

#include "phone/imports.h"
#include "phone/xr.h"

namespace flat::phone {
namespace {
std::atomic<int> g_age{10000};  // Android's own number for a program that is still being written

// Nothing has to be freed in one. Left as it is, it works for whoever comes too late.
int keep_mutex(pthread_mutex_t* mutex) {
  if (pthread_mutex_trylock(mutex)) return EBUSY;
  return pthread_mutex_unlock(mutex);
}

int wait_through(sem_t* semaphore) {
  int out;
  do out = sem_wait(semaphore);
  while (out == -1 && errno == EINTR);
  return out;
}

// Whether Android has forgotten a thread. It keeps them in a list, whose links are the first thing in each one's own memory, from Android 5
// on. That memory may be gone or another's by now, so the kernel reads it, which says no where the program would end. There is no list and no
// lock of our own on purpose: a game's garbage collector stops its threads wherever they are, and asks about each of them meanwhile.
struct Links {
  const Links *next, *before;
};
bool read(const Links* at, Links& out) {
  const iovec to{&out, sizeof(out)}, from{const_cast<Links*>(at), sizeof(out)};
  return process_vm_readv(getpid(), &to, 1, &from, 1, 0) == ssize_t(sizeof(out));
}
bool is_gone(pthread_t thread) {
  if (!thread || pthread_equal(thread, pthread_self())) return false;
  const int error = errno;
  const auto* const own = reinterpret_cast<const Links*>(thread);
  bool gone = true;
  for (int i = 0; gone && i < 8; ++i) {  // the links change while others come and go: three looks were too few for 6 of 1,000,000
    Links links, other;
    if (!read(own, links)) {
      gone = errno == EFAULT;  // there is no such memory; for any other reason Android decides
      break;
    }
    gone = !(links.next && read(links.next, other) && other.before == own) && !(links.before && read(links.before, other) && other.next == own);
  }
  errno = error;
  return gone;
}
pid_t number_of(pthread_t thread) { return is_gone(thread) ? -1 : pthread_gettid_np(thread); }
template <auto F> struct Asked;
template <class... A, int (*F)(pthread_t, A...)> struct Asked<F> {
  static int call(pthread_t thread, A... rest) { return is_gone(thread) ? ESRCH : F(thread, rest...); }
};

template <class F> Call led(const char* name, F* from, std::type_identity_t<F>* to) { return {name, reinterpret_cast<void*>(from), reinterpret_cast<void*>(to)}; }
#define ASKED(name) led(#name, &::name, &Asked<&::name>::call)
}  // namespace

void set_age(int android) { g_age = android > 0 ? android : 10000; }
int age() { return g_age; }

void adapt_rules(const GameLibrary& library) {
  if (g_age >= 28) return;
  std::vector<Call> calls{led("pthread_mutex_destroy", &::pthread_mutex_destroy, &keep_mutex)};
  if (g_age < 26)
    calls.insert(calls.end(), {ASKED(pthread_join), ASKED(pthread_detach), led("pthread_gettid_np", &::pthread_gettid_np, &number_of), ASKED(pthread_getcpuclockid),
                               ASKED(pthread_getname_np), ASKED(pthread_getschedparam), ASKED(pthread_kill), ASKED(pthread_setname_np), ASKED(pthread_setschedparam),
                               ASKED(pthread_setschedprio)});
  if (g_age < 24) calls.push_back(led("sem_wait", &::sem_wait, &wait_through));
  std::ranges::sort(calls, {}, &Call::name);
  if (const int count = library.replace(calls)) PHONE_LOG("%s: %d calls go by the rules of Android %s", library.name.data(), count, g_age < 24 ? "6" : g_age < 26 ? "7" : "8");
}

void spare_openssl() {
  const auto what = openssl_capabilities(getauxval(AT_HWCAP));
  if (!what.empty() && !setenv("OPENSSL_armcap", what.c_str(), 0)) PHONE_LOG("this processor checks signed addresses: OpenSSL goes without its vector unit");
}
}  // namespace flat::phone
#else
namespace flat::phone {
void set_age(int) {}
int age() { return 0; }
void adapt_rules(const GameLibrary&) {}
void spare_openssl() {}
}  // namespace flat::phone
#endif
