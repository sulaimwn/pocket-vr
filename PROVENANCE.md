# Where the files come from

This repository holds no file of Venture (GPL-3.0), the app it grew out of. The
app it builds contains one library that is Venture's: the translator for 32-bit
games, built from the owner's fork (https://github.com/sulaimwn/Venture, at the
commit named in `.github/workflows/build.yml`) with the notices it needs.

- `app/cpp/phone` (but `math.h`, `exports.map`), `Phone*.java`, `demo`, `tests/rig_test.cpp` and
  `com/venture/runtime/NativeLoader.java` were written for the same owner's phone mode and
  moved here on 2026-12-23.
- `app/cpp/phone/math.h` was written anew: the old one was close to a Venture file.
- `app/cpp/phone/vrapi.*`, `old_names.cpp`, `no_camera.cpp` were written here. What VrApi's
  structures look like and what games do with them was learnt from Venture's own
  implementation; no code of it, and none of the headset maker's, was copied.
- Everything else was written here.
- Khronos' OpenXR headers (Apache-2.0 or MIT) are fetched by the build.
- The answers to OpenXR extensions follow Khronos' public specification. Reference
  spaces that only a headset maker's tools use are not in it: the runtime logs their
  numbers when a game asks and gives the stage.
