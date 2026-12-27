// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace flat::phone {
// What a game hands to OpenXR can have more behind it: a pointer to the next structure, and so on until one is null. Whether something can lie
// where such a pointer leads: older plug-ins of Meta's leave it unset. On a headset it happens to be zero, here it was 0x3c5. ARM leaves the
// topmost byte to whoever wants to mark a pointer.
inline bool leads_on(const void* next) {
  const auto at = std::uint64_t(reinterpret_cast<std::uintptr_t>(next));
  return at >= 0x10000 && at % alignof(void*) == 0 && !(at >> 48 & 0xff);
}
}  // namespace flat::phone
