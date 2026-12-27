// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/imports.h"

#include <android/dlext.h>
#include <sys/mman.h>
#include <signal.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <utility>

#include "phone/game_gles.h"
#include "phone/game_vulkan.h"
#include "phone/old_rules.h"
#include "phone/paths.h"
#include "phone/runtime.h"
#include "phone/xr.h"

namespace flat::phone {
#if defined(__LP64__) && FLAT_LAB  // 32-bit ARM's tables have another shape
GameLibrary GameLibrary::read(const dl_phdr_info& info, std::string_view name) {
  GameLibrary out;
  out.name = name;
  out.base_ = info.dlpi_addr;
  const ElfW(Dyn)* dynamic = nullptr;
  for (int i = 0; i < info.dlpi_phnum; ++i) {
    const auto& p = info.dlpi_phdr[i];
    if (p.p_type == PT_DYNAMIC) dynamic = reinterpret_cast<const ElfW(Dyn)*>(out.base_ + p.p_vaddr);
    if (p.p_type == PT_GNU_RELRO) out.relro_ = out.base_ + p.p_vaddr, out.relro_end_ = out.relro_ + p.p_memsz;
  }
  const ElfW(Rela) *functions = nullptr, *data = nullptr;
  std::size_t function_bytes = 0, data_bytes = 0;
  for (; dynamic && dynamic->d_tag != DT_NULL; ++dynamic) {
    const auto address = out.base_ + dynamic->d_un.d_ptr;
    switch (dynamic->d_tag) {
      case DT_SYMTAB: out.symbols_ = reinterpret_cast<const ElfW(Sym)*>(address); break;
      case DT_STRTAB: out.strings_ = reinterpret_cast<const char*>(address); break;
      case DT_JMPREL: functions = reinterpret_cast<const ElfW(Rela)*>(address); break;
      case DT_PLTRELSZ: function_bytes = dynamic->d_un.d_val; break;
      case DT_RELA: data = reinterpret_cast<const ElfW(Rela)*>(address); break;
      case DT_RELASZ: data_bytes = dynamic->d_un.d_val; break;
      default: break;
    }
  }
  if (!out.symbols_ || !out.strings_) return out;
  if (functions) out.functions_ = {functions, function_bytes / sizeof(ElfW(Rela))};
  if (data) out.data_ = {data, data_bytes / sizeof(ElfW(Rela))};
  return out;
}

// Those that go by a name, with their places in the tables.
template <class F> void GameLibrary::each(F&& visit) const {
  for (const auto table : {functions_, data_})
    for (const auto& entry : table)
      if (const auto symbol = ELF64_R_SYM(entry.r_info)) visit(std::string_view(strings_ + symbols_[symbol].st_name), base_ + entry.r_offset);
}

bool GameLibrary::calls(std::string_view function) const {
  bool out = false;
  each([&](std::string_view name, ElfW(Addr)) { out |= name == function; });
  return out;
}

int GameLibrary::replace(std::span<const Call> calls) const {
  const auto page = ElfW(Addr)(getpagesize());
  int count = 0;
  each([&](std::string_view name, ElfW(Addr) address) {
    const auto call = std::ranges::lower_bound(calls, name, {}, &Call::name);
    if (call == calls.end() || call->name != name) return;
    auto* const slot = reinterpret_cast<void**>(address);
    if (*slot != call->from) return;
    auto* const start = reinterpret_cast<void*>(address & ~(page - 1));
    if (mprotect(start, page, PROT_READ | PROT_WRITE)) return;
    *slot = call->to;
    if (address >= relro_ && address < relro_end_) mprotect(start, page, PROT_READ);
    ++count;
  });
  return count;
}
void GameLibrary::replace(const char* function, void* from, void* to) const {
  const Call one{function, from, to};
  if (replace(std::span(&one, 1))) PHONE_LOG("%s: %s adapted", name.data(), function);
}
#endif

bool through_a_layer() {
  static const bool layer = [] {
    char bridge[PROP_VALUE_MAX]{};
    return __system_property_get("ro.dalvik.vm.native.bridge", bridge) > 0 && std::strcmp(bridge, "0");
  }();
  return layer;
}

#if defined(__LP64__) && FLAT_LAB
namespace {
// The layer has an environment of its own for them, which knows nothing of what a game's Java code puts into the phone's.
char* phones_getenv(const char* name) {
  if (char* own = getenv(name)) return own;
  auto* env = name ? java_env() : nullptr;
  if (!env || env->ExceptionCheck() || env->PushLocalFrame(4)) return nullptr;
  if (const auto os = env->FindClass("android/system/Os"))
    if (const auto value = jstring(env->CallStaticObjectMethod(os, env->GetStaticMethodID(os, "getenv", "(Ljava/lang/String;)Ljava/lang/String;"), env->NewStringUTF(name)))) {
      const char* text = env->GetStringUTFChars(value, nullptr);
      if (text) setenv(name, text, 1), env->ReleaseStringUTFChars(value, text);
    }
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->PopLocalFrame(nullptr);
  return getenv(name);
}
}  // namespace
#endif

void adapt_game(const char* folder) {
#if defined(__LP64__) && FLAT_LAB
  static std::mutex mutex;
  static std::string known;
  std::string directory;
  {
    std::lock_guard lock(mutex);
    if (folder) {
      // The linker names libraries by their real path, and /data/user/0 is another name for /data/data.
      std::array<char, PATH_MAX> real{};
      known = realpath(folder, real.data()) ? real.data() : folder;
      if (!known.ends_with('/')) known += '/';
    }
    directory = known;
  }
  // One thread at a time: the linker keeps the list to itself meanwhile. It also does while it runs a new library's
  // first code, which may come here: so no lock of our own is held.
  if (!directory.empty()) dl_iterate_phdr([](dl_phdr_info* info, std::size_t, void* data) {
    const auto& home = *static_cast<const std::string*>(data);
    const std::string_view path = info->dlpi_name ? info->dlpi_name : "";
    if (!path.starts_with(home)) return 0;
    // Each once: a big game's tables are long. The linker's lock guards this list, too.
    [[clang::no_destroy]] static std::set<std::pair<ElfW(Addr), std::string>> done;
    static unsigned long long unloaded = 0;
    static int went_by = 0;  // of a game with a mod some are loaded before its age is known (Shell.first)
    if (std::exchange(unloaded, info->dlpi_subs) != info->dlpi_subs || std::exchange(went_by, age()) != age()) done.clear();
    if (done.contains({info->dlpi_addr, std::string(path)})) return 0;
    if (homes_known()) done.emplace(info->dlpi_addr, path);
    const auto library = GameLibrary::read(*info, path.substr(home.size()));
    adapt_graphics(library);
    adapt_vulkan(library);
    adapt_paths(library);
    if (homes_known()) adapt_rules(library);
    if (through_a_layer()) library.replace("getenv", reinterpret_cast<void*>(&getenv), reinterpret_cast<void*>(&phones_getenv));
    return 0;
  }, &directory);
#endif
}

#if defined(__LP64__) && FLAT_LAB
namespace {
int ended_by_game(pid_t who, int signal) { return who == getpid() && signal == SIGKILL && outlives(true) ? 0 : ::kill(who, signal); }
void left_by_game(int with) {  // whoever calls this counts on not coming back
  outlives(false);
  ::_exit(with);
}
void* load_and_adapt(const char* name, int flags, const android_dlextinfo* how) {
  char room[PATH_MAX];  // Java may have looked for the library at its place on a headset, and found it (adapt_java_paths)
  auto* const library = android_dlopen_ext(own_place(name, room, sizeof(room)), flags, how);  // it says itself for whom that is
  if (library) adapt_game();
  return library;
}
}  // namespace
#endif

void adapt_android() {
#if defined(__LP64__) && FLAT_LAB
  dl_iterate_phdr([](dl_phdr_info* info, std::size_t, void*) {
    const std::string_view path = info->dlpi_name ? info->dlpi_name : "", name = path.substr(path.rfind('/') + 1);
    if (name == "libart.so") adapt_code_loader(GameLibrary::read(*info, name));
    // Java's files, where until Android 14 the third opened a zip, and then those that Java code comes from.
    for (const std::string_view one : {"libjavacore.so", "libopenjdk.so", "libopenjdkjvm.so", "libart.so", "libartbase.so", "libdexfile.so", "libziparchive.so"})
      if (name == one) adapt_java_paths(GameLibrary::read(*info, name));
    if (name == "libandroid_runtime.so") {  // Process.killProcess and System.exit
      const auto library = GameLibrary::read(*info, name);
      library.replace("kill", reinterpret_cast<void*>(&::kill), reinterpret_cast<void*>(&ended_by_game));
      library.replace("_exit", reinterpret_cast<void*>(&::_exit), reinterpret_cast<void*>(&left_by_game));
    }
    if (name == "libnativeloader.so") GameLibrary::read(*info, name).replace("android_dlopen_ext", reinterpret_cast<void*>(&android_dlopen_ext), reinterpret_cast<void*>(&load_and_adapt));
    return 0;
  }, nullptr);
#endif
}
}  // namespace flat::phone
