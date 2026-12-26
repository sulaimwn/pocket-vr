// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace flat::phone {
class GameLibrary;

// Most games ask Android where their files go, and get folders of their own
// (GameContext.java). Some write the place on a headset by hand:
// /sdcard/Android/obb/<package>, which Android keeps from every app but the one
// of that name. For the opened game, and for it alone, such a path leads to its
// folder here. So does the one that Unreal's games share there, UE4Game, for
// which an app has to be allowed all of the phone's files.
struct GameHomes {
  std::string package;
  std::string outside;    // obb, files, cache and media are in it
  std::string data;       // /data/data/<package>
  std::string libraries;  // /data/data/<package>/lib
  bool unreal = false;    // whether the shared folder leads here, too
};
void set_homes(GameHomes);
bool homes_known();

// Writes the path that `path` leads to; false when it is to be used as it is.
bool moved_path(const GameHomes&, const char* path, char* out, std::size_t room);

// Has the library's calls for files go through that. A font that the phone does not have leads to its plain one.
void adapt_paths(const GameLibrary&);
// The same for the two libraries behind Java's own files: a game's Java half writes such places by hand as well.
void adapt_java_paths(const GameLibrary&);
}  // namespace flat::phone
