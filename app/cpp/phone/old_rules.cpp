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

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <set>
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

// The threads that the game has made, by the one name it knows. A name is used again: what is known of an older one is forgotten then.
// Of those that somebody else made nothing is said here, and Android decides.
struct Threads {
  std::mutex mutex;
  std::set<pthread_t> left;   // nobody will wait for these
  std::set<pthread_t> ended;  // their work is done
  std::set<pthread_t> gone;   // Android knows them no longer

  // A new one ends, for this list, only after its maker knows its name.
  int make(pthread_t* thread, const pthread_attr_t* how, void* (*start)(void*), void* with) {
    int leaves = PTHREAD_CREATE_JOINABLE;
    if (how) pthread_attr_getdetachstate(how, &leaves);
    std::lock_guard lock(mutex);
    if (const int out = pthread_create(thread, how, start, with)) return out;
    gone.erase(*thread), ended.erase(*thread), left.erase(*thread);
    if (leaves == PTHREAD_CREATE_DETACHED) left.insert(*thread);
    return 0;
  }
  void leave(pthread_t thread) {
    std::lock_guard lock(mutex);
    if (ended.erase(thread)) gone.insert(thread);
    else left.insert(thread);
  }
  void end(pthread_t thread) {
    std::lock_guard lock(mutex);
    if (left.erase(thread)) gone.insert(thread);
    else ended.insert(thread);
  }
  void joined(pthread_t thread) {
    std::lock_guard lock(mutex);
    ended.erase(thread), left.erase(thread), gone.insert(thread);
  }
  bool is_gone(pthread_t thread) {
    std::lock_guard lock(mutex);
    if (!gone.contains(thread)) return false;
    if (!pthread_equal(thread, pthread_self())) return true;
    gone.erase(thread);  // somebody else made a new one of that name
    return false;
  }
};
Threads& threads() {
  static auto* const all = new Threads;  // some end after everything else
  return *all;
}

struct Begin {
  void* (*start)(void*);
  void* with;
};
void* begin(void* data) {
  static const pthread_key_t last = [] {  // its last word is said when the thread ends, also by pthread_exit
    pthread_key_t made;
    pthread_key_create(&made, [](void*) { threads().end(pthread_self()); });
    return made;
  }();
  const Begin own = *std::unique_ptr<Begin>(static_cast<Begin*>(data));
  pthread_setspecific(last, &threads());
  return own.start(own.with);
}
int create(pthread_t* thread, const pthread_attr_t* how, void* (*start)(void*), void* with) {
  auto own = std::make_unique<Begin>(start, with);
  const int out = threads().make(thread, how, begin, own.get());
  if (!out) static_cast<void>(own.release());
  return out;
}
int join(pthread_t thread, void** result) {
  if (threads().is_gone(thread)) return ESRCH;
  const int out = pthread_join(thread, result);
  if (!out) threads().joined(thread);
  return out;
}
int detach(pthread_t thread) {
  if (threads().is_gone(thread)) return ESRCH;
  const int out = pthread_detach(thread);
  if (!out) threads().leave(thread);
  return out;
}
pid_t number_of(pthread_t thread) { return threads().is_gone(thread) ? -1 : pthread_gettid_np(thread); }
template <auto F> struct Asked;
template <class... A, int (*F)(pthread_t, A...)> struct Asked<F> {
  static int call(pthread_t thread, A... rest) { return threads().is_gone(thread) ? ESRCH : F(thread, rest...); }
};

template <class F> Call led(const char* name, F* from, std::type_identity_t<F>* to) { return {name, reinterpret_cast<void*>(from), reinterpret_cast<void*>(to)}; }
#define ASKED(name) led(#name, &::name, &Asked<&::name>::call)
}  // namespace

void set_age(int android) { g_age = android > 0 ? android : 10000; }

void adapt_rules(const GameLibrary& library) {
  if (g_age >= 28) return;
  std::vector<Call> calls{led("pthread_mutex_destroy", &::pthread_mutex_destroy, &keep_mutex)};
  if (g_age < 26)
    calls.insert(calls.end(), {led("pthread_create", &::pthread_create, &create), led("pthread_join", &::pthread_join, &join), led("pthread_detach", &::pthread_detach, &detach),
                               led("pthread_gettid_np", &::pthread_gettid_np, &number_of), ASKED(pthread_getcpuclockid), ASKED(pthread_getname_np), ASKED(pthread_getschedparam),
                               ASKED(pthread_kill), ASKED(pthread_setname_np), ASKED(pthread_setschedparam), ASKED(pthread_setschedprio)});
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
void adapt_rules(const GameLibrary&) {}
void spare_openssl() {}
}  // namespace flat::phone
#endif
