// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/android_game/vrapi/bad_array_length.cpp; changed December 2026.
// libvrapi.so, the name games of the older system look for. Its functions are in
// the runtime it is linked to (vrapi.cpp). What is left for it: plugins of that
// time took parts of the C++ library from it, as the headset maker's had them, and
// Android refuses a whole library for one missing name. Some got the standard
// errors and __cxa_guard_ from Android's own, which the maker's was linked to
// (ALVR for the Go). old_names.txt lists them all.
// This one is in no C++ library any more.
#include <new>

namespace std {
class __attribute__((visibility("default"))) bad_array_length : public bad_alloc {
 public:
  bad_array_length() noexcept;
  ~bad_array_length() override;
  const char* what() const noexcept override;
};
bad_array_length::bad_array_length() noexcept = default;
bad_array_length::~bad_array_length() = default;
const char* bad_array_length::what() const noexcept { return "bad_array_length"; }
}  // namespace std
