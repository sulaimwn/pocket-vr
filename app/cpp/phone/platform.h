// SPDX-License-Identifier: GPL-3.0-or-later
// Meta's services, on a device where nobody is signed in to Meta.
//
// A game's own copy of Meta's Platform SDK is only a loader. It looks for the rest of itself in the
// headset's store app, and where there is none it ends the game, also one that would play on without
// friends and rankings. Here it finds this instead (EntryPoint.java): it starts, and refuses whatever
// it is asked with the error a headset gives when nobody is signed in. That goes for "was this game
// bought?" as well: it is never answered with yes, so a game that insists on that closes, as its maker
// wants it. There is no user either, and none is made up.
#pragma once
#include <cstdint>
#include <string>

namespace flat::phone {
// Finds a function of the SDK by its name; never null. The translator of 32-bit games looks for it by its own.
extern "C" __attribute__((visibility("default"))) void* platform_function(const char* name);
// Told once for each thing a game asks for and does not get.
void set_refused(void (*told)(const char* request));
// Where the saves go that a game leaves to Meta's service to keep: in its own folder. It need not exist yet.
void set_save_folder(std::string);
}  // namespace flat::phone
