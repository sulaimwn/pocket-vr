// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <elf.h>
#include <link.h>

#include <span>
#include <string_view>

namespace flat::phone {
// A call that goes elsewhere: its name, where Android has it, and what comes instead.
struct Call {
  std::string_view name;
  void *from, *to;
};

// One of the game's own 64-bit libraries, and the calls it makes to Android's
// through the tables the linker filled in for it.
class GameLibrary {
 public:
  std::string_view name;  // libunity.so
  bool calls(std::string_view function) const;
  // Only what the library has from Android goes elsewhere. `calls` are in the order of their names. Returns how many it was.
  int replace(std::span<const Call> calls) const;
  void replace(const char* function, void* from, void* to) const;  // the same for one, and says so in the log

  static GameLibrary read(const dl_phdr_info&, std::string_view name);

 private:
  template <class F> void each(F&& visit) const;
  ElfW(Addr) base_ = 0, relro_ = 0, relro_end_ = 0;
  const ElfW(Sym)* symbols_ = nullptr;
  const char* strings_ = nullptr;
  std::span<const ElfW(Rela)> functions_, data_;
};

// Makes the game's libraries fit for a phone: game_gles.h, paths.h and old_rules.h say how.
// Call it once they are loaded and before they run. `folder` holds them;
// without one it is the one given before, for those that were loaded since.
void adapt_game(const char* folder = nullptr);
// Android's own half of the same process, once the game's folders are known: the libraries behind Java's files, and the one that loads
// what the game's Java code or a native activity asks for. What that loads is made fit before anything calls it; only its global objects are
// made earlier.
void adapt_android();
// The game's Java code is about to end the process. True when it goes on instead, if it can (PhoneScreen.java, jni.cpp).
bool outlives(bool can);

// Whether this is an emulator that runs ARM programs through a layer.
bool through_a_layer();
}  // namespace flat::phone
