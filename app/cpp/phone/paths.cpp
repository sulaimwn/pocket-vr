// SPDX-License-Identifier: GPL-3.0-or-later
#undef _FORTIFY_SOURCE  // whose stand-ins for the functions below have no address
#include "phone/paths.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

#if defined(__ANDROID__) && defined(__LP64__) && FLAT_LAB
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <media/NdkMediaExtractor.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "phone/compositor.h"
#include "phone/imports.h"
#include "phone/xr.h"

// What the NDK's headers make of some calls, with their checks of sizes.
extern "C" {
int __open_2(const char*, int);
int __openat_2(int, const char*, int);
ssize_t __readlink_chk(const char*, char*, size_t, size_t);
}
#endif

namespace flat::phone {
bool moved_path(const GameHomes& homes, const char* path, char* out, std::size_t room) {
  if (!path || *path != '/' || homes.package.empty()) return false;
  const bool unreal = homes.unreal && (std::strstr(path, "/UE4Game") || std::strstr(path, "/UnrealGame"));
  if (!unreal && !std::strstr(path, homes.package.c_str())) return false;
  std::string_view rest(path);
  const auto step = [&rest] {
    while (rest.starts_with('/')) rest.remove_prefix(1);
    const auto one = rest.substr(0, rest.find('/'));
    rest.remove_prefix(one.size());
    return one;
  };
  const std::string* home = nullptr;
  std::string_view inside;
  auto first = step();
  if (first == "data") {
    first = step();
    if (first != "data" && !(first == "user" && step() == "0")) return false;
    if (step() != homes.package) return false;
    home = &homes.data;
    if (rest == "/lib" || rest.starts_with("/lib/")) home = &homes.libraries, rest.remove_prefix(4);
  } else {
    if (first == "storage") {
      const auto volume = step(), user = step();
      if (volume != "emulated" && !(volume == "self" && user == "primary")) return false;
    } else if (first == "mnt" ? step() != "sdcard" : first != "sdcard") return false;
    const auto folder = step();
    home = &homes.outside;
    if (unreal && folder == "UE4Game") inside = "/files/UE4Game";
    else if (unreal && folder == "UnrealGame") inside = "/files/UnrealGame";
    else if (folder == "Android") {
      const auto kind = step();
      if (step() != homes.package) return false;
      if (kind == "obb") inside = "/obb";
      else if (kind == "media") inside = "/media";
      else if (kind != "data") return false;
    } else return false;
  }
  if (home->empty() || home->size() + inside.size() + rest.size() >= room) return false;
  out = std::ranges::copy(*home, out).out;
  out = std::ranges::copy(inside, out).out;
  *std::ranges::copy(rest, out).out = '\0';
  return true;
}

bool is_own(const GameHomes& homes, const char* path) {
  // Whose folder it is in, and for which of the phone's users. The first one's has two names.
  const auto whose = [](std::string_view name) -> std::pair<std::string_view, std::string_view> {
    std::string_view user = "0";
    if (name.starts_with("/data/data/")) name.remove_prefix(11);
    else if (name.starts_with("/data/user/")) {
      name.remove_prefix(11);
      user = name.substr(0, name.find('/'));
      name.remove_prefix(std::min(user.size() + 1, name.size()));
    } else return {};
    return {user, name.substr(0, name.find('/'))};
  };
  const std::string_view name(path ? path : "");
  const auto own = whose(homes.data);
  if (!own.second.empty() && whose(name) == own) return true;
  return !homes.outside.empty() && name.starts_with(homes.outside) && name.substr(homes.outside.size()).starts_with('/');
}

std::string processors_load(long long hundredths, int processors) {
  std::string out;
  for (int i = -1; i < processors; ++i) {
    const long long all = hundredths * (i < 0 ? processors : 1), busy = all / 10;
    out += "cpu" + (i < 0 ? " " : std::to_string(i)) + " " + std::to_string(busy) + " 0 " + std::to_string(busy) + " " + std::to_string(all - 2 * busy) + " 0 0 0 0 0 0\n";
  }
  return out + "intr 0\nctxt 0\nbtime 0\nprocesses 1\nprocs_running 1\nprocs_blocked 0\n";
}

#if defined(__ANDROID__) && defined(__LP64__) && FLAT_LAB
namespace {
[[clang::no_destroy]] GameHomes g_homes;  // set before the game runs
bool g_own_code = false, g_shows_load = false;
// Once libahead.so is there: the calls of Java's files, from where adapt_java_paths has led them to that library's own.
[[clang::no_destroy]] std::vector<Call> g_through_ahead;

// Earlier Androids, a headset's among them, had a file for each cut of their letters. Today's have fewer.
const char* missing_font(const char* path) {
  if (!path || std::strncmp(path, "/system/fonts/", 14) || !::access(path, F_OK)) return nullptr;
  for (const char* plain : {"/system/fonts/RobotoStatic-Regular.ttf", "/system/fonts/Roboto-Regular.ttf", "/system/fonts/DroidSans.ttf"})
    if (!::access(plain, F_OK)) return plain;
  return nullptr;
}

// Written anew for each look at it, since a game may compare two.
bool load_page(const char* path, char* out, std::size_t room) {
  if (!g_shows_load || !path || std::strcmp(path, "/proc/stat")) return false;
  timespec now{};
  clock_gettime(CLOCK_BOOTTIME, &now);
  const auto text = processors_load(now.tv_sec * 100LL + now.tv_nsec / 10'000'000, int(sysconf(_SC_NPROCESSORS_CONF)));
  const std::string folder = g_homes.data + "/cache", page = folder + "/load", fresh = page + std::to_string(gettid());
  if (page.size() >= room) return false;
  ::mkdir(folder.c_str(), 0700);
  const int file = ::open(fresh.c_str(), O_CREAT | O_TRUNC | O_WRONLY | O_CLOEXEC, 0600);
  const bool whole = file >= 0 && ::write(file, text.data(), text.size()) == ssize_t(text.size());
  if (file >= 0) ::close(file);
  if (!whole || ::rename(fresh.c_str(), page.c_str())) return false;
  *std::ranges::copy(page, out).out = '\0';
  return true;
}

class Place {
 public:
  explicit Place(const char* path) : path_(moved_path(g_homes, path, moved_, sizeof(moved_)) ? moved_ : path), moves_(path_ != path) {}
  operator const char*() const { return path_; }

 protected:
  char moved_[PATH_MAX];
  const char* path_;
  bool moves_;
};
// Whether a file that Java code is about to come from can be written to.
int asked_of_code(const char* path, int how) {
  const Place to(path);
  struct stat about{};
  if (g_own_code && how == W_OK && is_own(g_homes, to) && !::stat(to, &about) && S_ISREG(about.st_mode)) return errno = EACCES, -1;
  return ::access(to, how);
}

struct GamesPlace : Place {
  explicit GamesPlace(const char* path) : Place(path) {
    if (moves_) return;
    if (const char* font = missing_font(path)) path_ = font;
    else if (load_page(path, moved_, sizeof(moved_))) path_ = moved_;
  }
};

// The same call with its first path, or the first after a folder's number, led there.
template <class To, auto F> struct Led;
template <class To, class R, class... A, R (*F)(const char*, A...)> struct Led<To, F> {
  static R call(const char* path, A... rest) { return F(To(path), rest...); }
};
template <class To, class R, class... A, R (*F)(int, const char*, A...)> struct Led<To, F> {
  static R call(int folder, const char* path, A... rest) { return F(folder, To(path), rest...); }
};

// A file that is made comes with its rights, as one more argument.
template <class Call> int open_file(int flags, va_list rest, Call&& call) {
  return call((flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE ? va_arg(rest, int) : 0);
}
template <class To> int led_open(const char* path, int flags, ...) {
  va_list rest;
  va_start(rest, flags);
  const int out = open_file(flags, rest, [&](int rights) { return ::open(To(path), flags, rights); });
  va_end(rest);
  return out;
}
template <class To> int led_openat(int folder, const char* path, int flags, ...) {
  va_list rest;
  va_start(rest, flags);
  const int out = open_file(flags, rest, [&](int rights) { return ::openat(folder, To(path), flags, rights); });
  va_end(rest);
  return out;
}
template <class To> int led_rename(const char* from, const char* to) { return ::rename(To(from), To(to)); }
template <class To> int led_symlink(const char* to, const char* name) { return ::symlink(To(to), To(name)); }
template <class To> int led_link(const char* to, const char* name) { return ::link(To(to), To(name)); }

// What the game loads itself is made fit as well, before its first use.
template <class To> void* led_dlopen(const char* name, int flags) {
  auto* const library = ::dlopen(To(name), flags);
  unsigned long long loaded = 0;
  dl_iterate_phdr([](dl_phdr_info* info, std::size_t, void* out) { return *static_cast<unsigned long long*>(out) = info->dlpi_adds, 1; }, &loaded);
  static std::atomic<unsigned long long> seen{};
  if (library && seen.exchange(loaded) != loaded) adapt_game();
  return library;
}

// Unity's newer versions open a video by its place.
template <class To> media_status_t led_AMediaExtractor_setDataSource(AMediaExtractor* reader, const char* path) {
  return ::AMediaExtractor_setDataSource(reader, To(path));
}

#define LED(name) Call{#name, reinterpret_cast<void*>(&::name), reinterpret_cast<void*>(&Led<To, &::name>::call)},
#define OWN(name) AS(name, name)
#define LATE(name) OWN(name)
#define AS(name, other) Call{#name, reinterpret_cast<void*>(&::name), reinterpret_cast<void*>(&led_##other<To>)},
template <class To> const Call kCalls[]{
#include "phone/led_calls.inc"
};
}  // namespace

void set_homes(GameHomes homes) {
  if (homes != g_homes) g_homes = std::move(homes);  // told twice where there is a mod, whose threads already go by them
}
const char* own_place(const char* path, char* room, std::size_t size) { return moved_path(g_homes, path, room, size) ? room : path; }
void allow_own_code(bool on) { g_own_code = on; }
void adapt_code_loader(const GameLibrary& library) { library.replace("access", reinterpret_cast<void*>(&::access), reinterpret_cast<void*>(&asked_of_code)); }
void show_load(bool on) { g_shows_load = on && ::access("/proc/stat", R_OK); }
bool homes_known() { return !g_homes.package.empty(); }
void adapt_paths(const GameLibrary& library) {
  if (!homes_known()) return;
  if (const int count = library.replace(kCalls<GamesPlace>)) PHONE_LOG("%s: %d calls for files adapted", library.name.data(), count);
}
void lead_ahead() {
  void* const library = homes_known() ? ::dlopen("libahead.so", RTLD_NOW) : nullptr;
  const auto names = library ? reinterpret_cast<const char* const* (*)()>(::dlsym(library, "flat_ahead_names")) : nullptr;
  const auto calls = library ? reinterpret_cast<void** (*)()>(::dlsym(library, "flat_ahead_calls")) : nullptr;
  if (!names || !calls) {
    PHONE_LOG("nothing goes ahead of Android's calls for files");
    return;
  }
  if (const auto vm = reinterpret_cast<void (*)(JavaVM*)>(::dlsym(library, "flat_ahead_vm"))) {
    JavaVM* own = nullptr;
    if (auto* env = java_env(); env && env->GetJavaVM(&own) == JNI_OK) vm(own);
  }
  int count = 0;
  g_through_ahead.clear();
  for (const char* const* name = names(); *name; ++name, ++count) {
    calls()[count] = std::ranges::find(kCalls<GamesPlace>, std::string_view(*name), &Call::name)->to;
    g_through_ahead.push_back({*name, std::ranges::find(kCalls<Place>, std::string_view(*name), &Call::name)->to, ::dlsym(library, *name)});
  }
  PHONE_LOG("%d calls for files are led from a library's first line on", count);
}
void adapt_java_paths(const GameLibrary& library) {
  std::vector<Call> calls;
  for (const auto& call : kCalls<Place>)
    if (call.name != "dlopen" && call.name != "AMediaExtractor_setDataSource") calls.push_back(call);
  if (const int count = library.replace(calls)) PHONE_LOG("Android's %s: %d calls for files adapted", library.name.data(), count);
  // A mod that watches one of them by its name alone finds the one in libahead.so, and expects Java's files there, too.
  if (!g_through_ahead.empty()) library.replace(g_through_ahead);
}
#else
void allow_own_code(bool) {}
void adapt_code_loader(const GameLibrary&) {}
void lead_ahead() {}
void show_load(bool) {}
void set_homes(GameHomes) {}
const char* own_place(const char* path, char*, std::size_t) { return path; }
bool homes_known() { return false; }
void adapt_paths(const GameLibrary&) {}
void adapt_java_paths(const GameLibrary&) {}
#endif
}  // namespace flat::phone
