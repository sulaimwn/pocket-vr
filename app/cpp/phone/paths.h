// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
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

// The same for one path, once the homes are known: `room` is where it goes if it leads elsewhere.
const char* own_place(const char* path, char* room, std::size_t size);

// Android 14 loads no code from a file that can still be written to, into a program as new as this one. Older games write some into their
// own folder and load it: Google's Firebase does in every Unity game that has it from before the end of 2023. Such a file is closed to
// writing as soon as it is open, which whoever opened it does not notice, and opened again to whoever writes it anew.
void seal_code(bool);
bool is_code(const GameHomes&, const char* path);

// Since Android 8 no app may read /proc/stat, which says how busy the processors are. Programs from before that did not expect a no: Node's
// os.cpus() has nothing then, and a WebXR browser stops there. For a game as old as that the name leads to a page of our own.
void show_load(bool);
std::string processors_load(long long hundredths, int processors);  // since the phone's start

// Has the library's calls for files go through that. A font that the phone does not have leads to its plain one.
void adapt_paths(const GameLibrary&);
// The same for the two libraries behind Java's own files: a game's Java half writes such places by hand as well.
void adapt_java_paths(const GameLibrary&);
}  // namespace flat::phone
