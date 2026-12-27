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
            ARM_LENGTH = 5, BARE_HANDS = 6, SEES_ROOM = 7, HEADSET = 8, REMOTE = 9, THROW_STRENGTH = 10, TAKES_ARROW = 11,
            CROUCH_TO = 12, LEAN_BY = 13, FOCUS = 14, STANCE = 15, FINGER_HOLDS = 16, HAND_TILT = 17, SIGHTS = 18, MAIN_HAND = 19,
            BLADE_UP = 20, BEAM_UP = 21, SMALL_BY = 22, MARKS = 23;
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
    /** The game is about to end its process, which can go on instead or not (imports.cpp). True when it does. */
    static boolean outlives(boolean can) {
        try {
            return PhoneScreen.outlives(can);
        } catch (RuntimeException e) {
            Report.failure("the game's other screen is lost", e);
            return false;
        }
    }
    static final String ASKED_IF_BOUGHT = "the game asked Meta whether it was bought";

    static native void start(int width, int height);
    /** The game's own libraries are loaded; its activity has not started them. */
    static native void loaded(String folder);
    /** The game's name, where its folders are that it may look for as on a headset (paths.h), and which Android it was made for (old_rules.h). */
    static native void homes(String game, String outside, String data, String libraries, boolean unreal, int age);
    /** What is loaded from here on has its calls for files led from its first line (paths.h). */
    static native void ahead();
    /** Where the places a game marks in the room are kept with its saves. */
    static native void keep(String file);
    /** The function that finds those of Meta's Platform SDK (platform.h). */
    static native long platform();
    static native void surface(Surface surface, int width, int height);
    static native void visible(boolean visible);
    /** A screen of the game's is made or comes back: from here on it may wait for its session, with Android's main thread in its hands. */
    static native void comes();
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
    /** The number of a movement by its name in moves.cpp, -1 for none. */
    static native int move(String name);
    /** About how many seconds one takes that is done at once. */
    static native float lasts(int move);
    /** A movement, which this hand makes or leads (rig.h). Which hands are open or closed after it that were not: 1 and 2 for
     *  the left and the right one that opens, 4 and 8 for those that close. */
    static native int begin(int move, int hand);
    /** Its button is let go, which that hand led; a slash goes the way (x, y), y up, or to and fro without one. As begin(). */
    static native int end(int move, int hand, float x, float y);
    /** As if it had not begun: nothing is thrown, and the hands keep what they hold. */
    static native void cancel(int move, int hand);
    /** Seconds until a hand that this move needs, or this hand alone for -1, has thrown or taken what it is about to. */
    static native float busy(int move, int hand);
    /** Whether this move, which was let go or ends by itself, is not over yet. */
    static native boolean goes(int move);
    /** After how many seconds of holding it is at its strongest; 0 when it is always the same. */
    static native float charges(int move);
    /** All moves stop where they are, and nothing is thrown. Who crouches stays down. */
    static native void drop();
    /** Turns the steering wheel both hands hold, from -1 to 1, or tilts a plane's stick, with y forward. */
    static native void guide(float x, float y);
    /** A blade swings that way, y up, through the point x metres to the right of where the player stands and y above the floor. */
    static native void stroke(int hand, float x, float y, float wayX, float wayY);
    /** The finger that drew the stroke is gone. */
    static native void restBlade(int hand);
    /** Leans to a side as the phone is tilted, from -1 to 1. */
    static native void lean(float side);
    /** Lets go of everything, and stands up. */
    static native void letAll();
    /** From here on all of the above moves a figure of the app's own (Figure), not the player in the game. */
    static native void tries(boolean on);
    /** Where the figure's head, hands and feet are (jni.cpp has the order): 27 numbers. */
    static native void pose(float[] out);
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
