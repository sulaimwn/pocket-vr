# FlatPlay (working title)

Opens standalone VR games you already have on an ordinary Android phone: one
full-screen view, with touch controls in place of the headset and controllers.
A game opens inside this app. Nothing is changed or installed.

This is the test app for the first question: can a game open inside another app
with public Android calls only?

- `app/java`: importing (`Importer`), the container (`GameFactory`, `GameContext`,
  `GamePackages`, `Screens`), the phone's screen and controls (`Phone*`).
- `app/cpp/phone`: the headset a phone stands in for, an OpenXR runtime that is its own loader.
- `demo`: our own small VR scene. `tests/open_test.py` opens games on an emulator.
- `tools/build.sh`: builds `out/flatplay.apk` and the demo games.

Rules: no hooks, no hidden Android calls, no faked answers about ownership or other
apps, no Meta libraries, no game downloads.

One exception to "no hooks" is left to settle before a release: `app/cpp/phone/game_gles.cpp`
answers two graphics set-up calls of games made from Meta's native samples (QuakeQuest)
in place of the driver, on phones whose driver lacks what those games look for.
