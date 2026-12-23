# Where the files come from

This project holds no file of Venture (GPL-3.0), the app it grew out of.

- `app/cpp/phone` (but `math.h`, `exports.map`), `Phone*.java`, `demo` and `tests/rig_test.cpp`
  were written for the same owner's phone mode and moved here on 2026-12-23.
- `app/cpp/phone/math.h` was written anew: the old one was close to a Venture file.
- Everything else was written here.
- Khronos' OpenXR headers (Apache-2.0 or MIT) are fetched by the build.
- The answers to OpenXR extensions follow Khronos' public specification. Reference
  spaces that only a headset maker's tools use are not in it: the runtime logs their
  numbers when a game asks and gives the stage.
