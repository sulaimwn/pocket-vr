// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.content.Context;
import android.os.Build;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.view.Surface;

/** libopenxr_loader.so (app/cpp/phone): the headset and controllers a phone stands in for. */
final class PhoneRuntime {
    // rig.h's numbers.
    static final int TOUCH = 0, GAMEPAD = 1;
    static final int LEFT_TRIGGER = 0, RIGHT_TRIGGER = 1, LEFT_GRIP = 2, RIGHT_GRIP = 3, X = 4, Y = 5, A = 6, B = 7,
            LEFT_STICK = 8, RIGHT_STICK = 9, MENU = 10, BUTTONS = 11;
    static final int VERTICAL_FOV = 0, EYE_HEIGHT = 1, REACH = 2, LEFT_STICK_USE = 3, REFRESH_RATE = 4,
            ARM_LENGTH = 5, BARE_HANDS = 6, SEES_ROOM = 7;
    static final int STICK_GAME = 0, STICK_WALKS = 1, STICK_SWINGS_ARMS = 2;

    static volatile boolean vibration = true;
    private static Vibrator vibrator;

    private PhoneRuntime() {}

    /** False when this game was not adapted for a phone's screen. */
    static boolean load(Context context) {
        try {
            System.loadLibrary("openxr_loader");
        } catch (UnsatisfiedLinkError e) {
            return false;
        }
        vibrator = (Vibrator) context.getSystemService(Context.VIBRATOR_SERVICE);
        return true;
    }

    // Called by the runtime on the game's threads; zero milliseconds stops.
    @SuppressWarnings("deprecation")
    static void vibrate(int milliseconds, int strength) {
        Vibrator v = vibrator;
        if (v == null || !vibration) return;
        try {
            if (milliseconds <= 0) v.cancel();
            else if (Build.VERSION.SDK_INT >= 26)
                v.vibrate(VibrationEffect.createOneShot(milliseconds, Math.max(1, Math.min(255, strength))));
            else v.vibrate(milliseconds);
        } catch (RuntimeException ignored) {
            // No permission or no motor.
        }
    }

    static native void start(int width, int height);
    /** The game's own libraries are loaded; its activity has not started them. */
    static native void loaded(String folder);
    static native void surface(Surface surface, int width, int height);
    static native void visible(boolean visible);
    static native void look(float yaw, float pitch);
    static native void button(int source, int button, float value);
    static native void stick(int source, int hand, float x, float y);
    static native void hold(int hand, float x, float y);
    static native void release(int hand);
    /** The arm stretches along the line of sight until its hand touches something, and holds on there (rig.h). */
    static native void reach(int hand, float x, float y);
    /** The hand goes to what is seen there, presses it and comes back. */
    static native void poke(float x, float y);
    static native void pull(int hand, float across, float up);
    static native void let(int hand);
    static native void tap(float x, float y);
    static native void recenter();
    /** The number of the game's VR session, which begins with 1; 0 while there is none. */
    static native int playing();
    /** How many pictures of the game the screen has shown. */
    static native int pictures();
    static native void set(int setting, float value);
}
