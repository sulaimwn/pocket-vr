# How Pocket VR works

Opens standalone VR games you already have on an ordinary Android phone: one
full-screen view, with touch controls in place of the headset and controllers.
A game opens inside this app. Its file is not changed and nothing is installed.

- `app/java`: the library (`MainActivity`, `LibraryView`, `Importer`), the container that opens a
  game, the phone's screen (`PhoneScreen`), and the controls with their profiles and the button maker
  ([controls.md](controls.md)).
- `app/cpp/phone`: the headset a phone stands in for. An OpenXR runtime that is its own loader, and
  VrApi, the system Quest games used before (`vrapi.cpp`), on the same head, hands and screen.
  Which parts of it games lean on was learnt from [Venture](https://github.com/Villagers654/Venture)
  (GPL-3.0); none of the headset maker's files are used, and a few files are from Venture ([provenance](provenance.md)).
  What a finger, the gyroscope or a gamepad does to the head and hands is in `rig.cpp`; the moves that a
  button plays, from crouching to reloading, are tables in `moves.cpp`.
- 32-bit games run through a translator, a library from the owner's fork of Venture
  (`src/android_translator`, GPL-3.0). The build takes a finished build of it from this repository's pre-release
  `translator-<commit>`, which `tools/take_translator.sh` makes; `Names` puts it in a game's way:
  each of the game's libraries gets a 64-bit stand-in by its name, and the translator runs the real one,
  whichever of the two VR systems it uses.
- Data files (`.obb` and others) are added like games, alone, together with one, or in one archive with it
  (`Extra`). One whose name does not say whose it is has the player choose; a game's own menu also takes a
  whole folder. They are kept in the game's own folder, where Unity asks for them; once this app may use all
  files, an Unreal game's are moved to `obb/<package>` in the phone's storage (`Extra.settle`). Other games write the place
  on a headset by hand, which Android keeps from every app but the one of that name: for the opened game, and
  for it alone, such a path leads to its folder here (`app/cpp/phone/paths.cpp`, through the tables in which
  the linker keeps a library's calls, `imports.cpp`). That also lets Unreal's games find theirs without
  access to all files, and save in a folder of their own instead of the one such games share there.
- `demo`: our own small VR scene, and a stand-in for a Unity game that checks what games count on.
  `tests/open_test.py` opens these and real games on an emulator or a real ARM processor, there also the stand-in with a
  mod in it (`tests/mod`), and walks through the settings and the button maker. `tests/android17.py` opens the stand-in on
  Android 17 and reads its log alone, because that emulator shows no picture. `tests/rig_test.cpp`, `tests/ProfileTest.java` and `tests/touch` need no phone.
  "Build and test" does so on GitHub for every push, with the free games of `tests/games.json` that the
  commit's message names ("[games: rtcw lambda]", or "[games]" for all but the conformance test and those marked
  "beyond"; without a word, one 32-bit game); "Play some games" plays a few
  with a build that is there already, traced and repeated as wanted.
- `tools/build.sh`: builds `out/pocket-vr.apk` and the demo games.

How a game opens, in the `:game` process:

1. `GameFactory` gives Android a class loader with the game's classes first and ours second.
2. Android makes screens, services and the application by the names in this app's manifest, which
   keeps numbered places for them (`Parts`). It gets the game's own classes instead, as children
   that `ClassMaker` writes on the phone (`Children`; `Unlocker` for classes marked final).
3. Those children call `Shell`, which gives each a `GameContext`: the game's own name, resources,
   folders and parts. Android's own classes, asking the same context, hear this app's name. What the
   game asks Android about itself is answered from its own manifest (`GamePackages`, `Answers`):
   Unreal's games play flat unless a screen of theirs has the headset's mark.
   An error that a game meets only because it is not installed, or because this app is made for a later
   Android than the game, does not end it when it comes in the middle of things (`Shell.goOn`).
4. `PhoneScreen` leaves the game's Android screens as they are until it begins to play in VR, and
   then shows the picture and the controls over the one that does.

Rules: only public Android calls, no hidden ones; no faked answers about ownership; no Meta libraries;
no game downloads. About other apps the game hears what Android says, but for three things. Whoever asks for the code
of Meta's store app gets the stand-in of the next paragraph. Google's services
count as missing (`GamePackages.isGoogles`): they turn away a game that they do not know as installed, some with
an error that ends it, and a headset has none. And the app that provides a headset's own screens
(`com.oculus.systemactivities`) counts as installed, because Unity's older versions begin with VR only where it
is (`GamePackages.known`).

A game's copy of Meta's Platform SDK is only a loader, which looks for the rest of itself in the headset's
store app and ends the game when there is none, also one that would play on without friends and rankings. Here
it finds a stand-in (`app/cpp/phone/platform.h` with `com.oculus.platform.loader.EntryPoint`; for the newest
games `horizonos.supplement.hzplatformclientcore`; for 32-bit ones through the translator) that starts and then
refuses every request that needs Meta or an account, as a headset does while nobody is signed in to Meta. It
answers only how the game was opened (by the player), and gives a folder for saves that a game would leave to
Meta's cloud. "Was this game bought?" is one of
them: it is never answered with yes, so a game that insists on it closes, and the library says why (`Trouble`).
No user is made up either.

What the game is told, and only the game's own process: that it runs on a headset, a Quest 2 (or another that the game's manifest lists instead, or that the player chose for it in the library), as
any emulator tells its games (`Shell.standIn` sets the device's maker and name, which
Unity's Oculus plugin asks for before it starts and engines choose their quality by; the
runtime's name says it is for Meta Quest and Oculus games), and that the headset has what this app stands in
for (`GamePackages.HAS`). A game made for Gear VR or Oculus Go hears of a Go and its one simple remote instead.
Android, stores and servers are told nothing of the kind.
Writing those fields stops working for apps that target Android 17 (API 37).

A mod that somebody built into a game with [Frida](https://frida.re) does here what it does in an installed game. Its script
runs while Android still loads its library, before anything of that could be made fit: so for such a game, and for it alone,
a library of ours comes first (`ahead.cpp`, `Shell.first`), whose calls for files go before Android's own. Which Frida works
on which Android is Frida's matter, and nothing is done for a mod that fakes what Meta's shop answers.

What only a headset's own system has, some games do not start without: `absent.cpp` and `extras.cpp`
answer for it, truthfully, that there is no recording camera, no avatar, nobody who takes statistics.
A game made for the player's own room gets a made-up living room (`room.cpp`): it is drawn where a
headset would show its cameras' picture, and known to the game as a scanned one is, with floor,
walls, a table, a couch and so on (`scene.cpp`). One that can do without the cameras is told that they are there,
and sees the made-up room through them, but hears nothing of its walls and furniture; one that does not name them is told
there are none. The player can choose another of the three in the menu. Bare hands (`hands.cpp`) are bent by what the controls
do; games that take no controllers get them by themselves, others by the menu.

`LAB=0 tools/build.sh` leaves out what an app store may not take: access to all files, which some
games need for their levels; services of the kind `specialUse`; the paths written by hand, above, also in Java, with the
library that goes ahead for mods, and the answer to Android's question about Java code that a game writes itself (`paths.cpp`);
what keeps a game's set-up open when the game ends its first process (`imports.cpp`);
the rules of older Androids and what OpenSSL is told of the
processor (`old_rules.cpp`); `app/cpp/phone/game_gles.cpp`, which answers a few graphics set-up calls
of games made from Meta's native samples, and of Unity's, in place of the driver, on phones whose
driver lacks what those games look for; and the orders the tests give (`MainActivity.orders`), which only a computer
connected over adb may use anyway.
