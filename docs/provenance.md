# Where the files come from

Pocket VR grew out of [Venture](https://github.com/Villagers654/Venture) (GPL-3.0-or-later, copyright
the Venture contributors). These files are taken from it and were changed in December 2026; each names
the file it comes from:

- `app/cpp/phone/old_names.cpp`
- `app/java/horizonos/app/container/TaskContainer.java`
- `app/java/horizonos/app/container/TaskContainerManager.java`
- `app/java/horizonos/os/Build.java`
- `app/java/metavr/os/Build.java`
- `app/java/vros/os/VrosBuild.java`
- `app/java/com/oculus/os/AnalyticsEvent.java`
- `app/java/com/oculus/os/UnifiedTelemetryLogger.java`
- `app/java/com/venture/runtime/NativeLoader.java`
- the two hand-bone tables in `app/cpp/phone/vrapi.cpp`

The app also contains two libraries that are Venture's, the translator for 32-bit games
(`libventure_a32.so`) and the stand-in it needs for each of a game's libraries (`libventure_a32_stub.so`). Both are
built from [our fork](https://github.com/sulaimwn/Venture) at the commit named in `.github/workflows/build.yml`.
`app/notices.txt` has the notices of what the translator is built with. The app shows them, with the
licences, under "About Pocket VR".

Everything not named above was written for this project:

- `app/cpp/phone`, `Phone*.java`, `demo` and `tests/rig_test.cpp` began as a phone mode in the fork and
  moved here on 2026-12-23. `math.h` was written anew, because the old one was close to a Venture file.
- What VrApi's structures look like and what games do with them was learnt from Venture's own
  implementation. None of the headset maker's code was copied.
- `platform_requests.inc` and `platform_texts.inc` hold only names of functions and numbers of messages in
  Meta's Platform SDK, which are needed to answer games. They agree with the tables Venture generates
  from the same published declarations. No file of the SDK is included.
- The answers to OpenXR extensions follow Khronos' public specification. Reference spaces that only a
  headset maker's tools use are not in it: the runtime logs their numbers when a game asks and gives
  the stage.

The build fetches Khronos' OpenXR headers (Apache-2.0 or MIT). The games in `tests/games.json` are links
to their makers' own releases; no game file is kept here.
