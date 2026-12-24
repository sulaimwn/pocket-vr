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
            ARM_LENGTH = 5, BARE_HANDS = 6, SEES_ROOM = 7, HEADSET = 8, REMOTE = 9, THROW_STRENGTH = 10, TAKES_ARROW = 11;
    static final int THROW = 0, SLASH = 1, PUNCH = 2, BLOCK = 3, BOW = 4;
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

    /** A game asked Meta's services for something, and is told that nobody is signed in. Once for each kind of question. */
    static void refused(String request) {
        Report.step("Meta's services: " + request + " is refused, nobody is signed in");
        String name = request.toLowerCase(java.util.Locale.ROOT);
        if (name.startsWith("entitlement")) Report.step(ASKED_IF_BOUGHT);
    }
    static final String ASKED_IF_BOUGHT = "the game asked Meta whether it was bought";

    static native void start(int width, int height);
    /** The game's own libraries are loaded; its activity has not started them. */
    static native void loaded(String folder);
    /** The game's name, and where its folders are that it may look for as on a headset (paths.h). */
    static native void homes(String game, String outside, String data, String libraries, boolean unreal);
    /** Where the places a game marks in the room are kept with its saves. */
    static native void keep(String file);
    /** The function that finds those of Meta's Platform SDK (platform.h). */
    static native long platform();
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
    /** A move of the whole arm, which this hand makes or leads (rig.h). */
    static native void begin(int move, int hand);
    /** Its button is let go; a slash goes the way (x, y), y up, or to and fro without one. The hands that open by it: 1 left, 2 right. */
    static native int end(int move, float x, float y);
    /** All moves stop where they are, and nothing is thrown. */
    static native void drop();
    /** The wrist turns by these angles about the view's axes: right, up, towards the player. */
    static native void turn(int hand, float x, float y, float z);
    static native void straighten(int hand);
    static native void tap(float x, float y);
    /** What the remote does that a game may take for the headset's own touchpad (Touchpad); 0 for most games. */
    static native int pad();
    static native void recenter();
    /** The number of the game's VR session, which begins with 1; 0 while there is none. */
    static native int playing();
    /** How many pictures of the game the screen has shown. */
    static native int pictures();
    static native void set(int setting, float value);
}
