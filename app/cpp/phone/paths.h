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
  bool operator==(const GameHomes&) const = default;
};
void set_homes(GameHomes);
bool homes_known();

// Writes the path that `path` leads to; false when it is to be used as it is.
bool moved_path(const GameHomes&, const char* path, char* out, std::size_t room);

// The same for one path, once the homes are known: `room` is where it goes if it leads elsewhere.
const char* own_place(const char* path, char* room, std::size_t size);

// Since Android 14 a program as new as this one gets no Java code out of a file that it could still write to. Older games write such files
// themselves and load them: Google's Firebase does in every Unity game that has it from before the end of 2023, and so do mods. Android asks
// the file system one question first (libart.so, DexFile_openDexFileNative; the same in Android 14 to 17). For a game that is older than the
// rule, and files in this app's own folders, where on those Androids nobody else writes, it hears no.
void allow_own_code(bool);
void adapt_code_loader(const GameLibrary&);
bool is_own(const GameHomes&, const char* path);

// Since Android 8 no app may read /proc/stat, which says how busy the processors are. Programs from before that did not expect a no: Node's
// os.cpus() has nothing then, and a WebXR browser stops there. For a game as old as that the name leads to a page of our own.
void show_load(bool);
std::string processors_load(long long hundredths, int processors);  // since the phone's start

// Has the library's calls for files go through that. A font that the phone does not have leads to its plain one.
void adapt_paths(const GameLibrary&);
// The same for Android's libraries behind Java's own files and Java code: a game's Java half writes such places by hand as well.
void adapt_java_paths(const GameLibrary&);

// All this comes when a library is loaded, before anything calls it. A few are at work while Android still loads them: the tool that mods are
// made with, runs the mod's script then. A game that has one in it gets a library of ours first (ahead.cpp), whose calls for files Android
// puts before its own ones for all that comes later.
void lead_ahead();
}  // namespace flat::phone
