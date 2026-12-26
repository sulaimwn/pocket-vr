// SPDX-License-Identifier: GPL-3.0-or-later
// libhzos.meta.so, a headset's own library, for games whose code is linked with it: Android refuses that code where it is missing
// (Names.java). Meta's Spatial SDK asks it for sound that comes from a place in the room, and is told that there is none.
#define NO_SOUND(name) extern "C" __attribute__((visibility("default"))) int name() { return -1; }
NO_SOUND(HzSpatialAudioStreamObject_create) NO_SOUND(HzSpatialAudioStreamObject_executeParameters) NO_SOUND(HzSpatialAudioStreamObject_destroy)
NO_SOUND(HzSpatialAudioStreamAmbisonic_create) NO_SOUND(HzSpatialAudioStreamAmbisonic_executeParameters) NO_SOUND(HzSpatialAudioStreamAmbisonic_destroy)
