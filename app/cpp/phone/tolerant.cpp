// SPDX-License-Identifier: GPL-3.0-or-later
// Functions of Android's C library that a game's libraries find here first,
// because they name this library before that one.
#include <dlfcn.h>

#include <cstddef>
#include <cstdint>

// ZDoom and its kin put a block's size in front of it, and have Android measure what comes after. A headset's memory
// manager answers that; a phone's ends the game, as it would for a broken block. Blocks begin at a multiple of 16.
extern "C" __attribute__((visibility("default"))) std::size_t malloc_usable_size(const void* block) {
  static const auto real = reinterpret_cast<std::size_t (*)(const void*)>(dlsym(dlopen("libc.so", RTLD_NOW), "malloc_usable_size"));
  const auto inside = reinterpret_cast<std::uintptr_t>(block) & 15;
  if (!real) return 0;
  const auto size = real(static_cast<const char*>(block) - inside);
  return size > inside ? size - inside : 0;
}
