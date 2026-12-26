// SPDX-License-Identifier: GPL-3.0-or-later
// A library that is linked with the headset's own, as games made with Meta's newer kits have them. Android loads it only where that one is.
#include <jni.h>

extern "C" int HzSpatialAudioStreamObject_create();
extern "C" JNIEXPORT jint JNICALL Java_com_unity3d_player_UnityPlayerActivity_sound(JNIEnv*, jclass) { return HzSpatialAudioStreamObject_create(); }
