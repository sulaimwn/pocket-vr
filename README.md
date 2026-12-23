# FlatPlay (working title)

Opens standalone VR games you already have on an ordinary Android phone: one
full-screen view, with touch controls in place of the headset and controllers.
A game opens inside this app. Its file is not changed and nothing is installed.

- `app/java`: the library (`MainActivity`, `LibraryView`, `Importer`), the container that opens a
  game, and the phone's screen and controls (`Phone*`).
- `app/cpp/phone`: the headset a phone stands in for. An OpenXR runtime that is its own loader, and
  VrApi, the system Quest games used before (`vrapi.cpp`), on the same head, hands and screen.
  Which parts of it games lean on was learnt from [Venture](https://github.com/Villagers654/Venture)
  (GPL-3.0); none of the headset maker's files are used.
- 32-bit games run through a translator, a library from the owner's fork of Venture
  (`src/android_translator`, GPL-3.0). The build takes it from there; `Names` puts it in a game's way:
  each of the game's libraries gets a 64-bit stand-in by its name, and the translator runs the real one,
  whichever of the two VR systems it uses.
- Data files (`.obb`) are added like games, alone, together with one, or in one archive with it
  (`Extra`). They are kept in the game's own folder, where Unity asks for them. Unreal looks in the
  phone's shared storage instead, so its files are put there once the app may use all files.
- `demo`: our own small VR scene, and a stand-in for a Unity game that checks what games count on.
  `tests/open_test.py` opens these and real games on an emulator.
  "Build and test" does so on GitHub for every push, with the free games of `tests/games.json` that the
  commit's message names ("[games: rtcw lambda]", or "[games]" for all); "Play some games" plays a few
  with a build that is there already, traced and repeated as wanted.
- `tools/build.sh`: builds `out/flatplay.apk` and the demo games.

How a game opens, in the `:game` process:

1. `GameFactory` gives Android a class loader with the game's classes first and ours second.
2. Android makes screens, services and the application by the names in this app's manifest, which
   keeps numbered places for them (`Parts`). It gets the game's own classes instead, as children
   that `ClassMaker` writes on the phone (`Children`; `Unlocker` for classes marked final).
3. Those children call `Shell`, which gives each a `GameContext`: the game's own name, resources,
   folders and parts. Android's own classes, asking the same context, hear this app's name.
4. `PhoneScreen` leaves the game's Android screens as they are until it begins to play in VR, and
   then shows the picture and the controls over the one that does.

Rules: only public Android calls, no hidden ones; no faked answers about ownership or other apps;
no Meta libraries; no game downloads.

What the game is told, and only the game's own process: that it runs on a headset, a Quest 2, as
any emulator tells its games (`Shell.standIn` sets the device's maker and name, which
Unity's Oculus plugin asks for before it starts and engines choose their quality by; the
runtime's name says it is for Meta Quest and Oculus games). Android, stores and servers are
told nothing of the kind, and a game that asks Meta whether it was bought gets no answer from us.
Writing those fields stops working for apps that target Android 17 (API 37).

What only a headset's own system has, some games do not start without: `absent.cpp` and `extras.cpp`
answer for it, truthfully, that there is no recording camera, no avatar, nobody who takes statistics.
A game that must see the player's room through the headset's cameras gets a plain grey one; one that
can do without is told there are no cameras. Bare hands (`hands.cpp`) are bent by what the controls
do; games that take no controllers get them by themselves, others by the menu.

`LAB=0 tools/build.sh` leaves out what an app store may not take: access to all files, which some
games need for their levels; `app/cpp/phone/game_gles.cpp`, which answers a few graphics set-up calls
of games made from Meta's native samples, and of Unity's, in place of the driver, on phones whose
driver lacks what those games look for; and the orders the tests give (`MainActivity.orders`), which only a computer
connected over adb may use anyway.
