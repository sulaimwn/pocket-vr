// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * For TouchTest: stands in for the class of the same name, whose other half is native. It keeps what is held now, and
 * hands everything on to the real rig (rig.cpp), a program of its own.
 */
final class PhoneRuntime {
    // The real one's numbers; TouchTest compares them.
    static final int TOUCH = 0, GAMEPAD = 1;
    static final int LEFT_TRIGGER = 0, RIGHT_TRIGGER = 1, LEFT_GRIP = 2, RIGHT_GRIP = 3, X = 4, Y = 5, A = 6, B = 7,
            LEFT_STICK = 8, RIGHT_STICK = 9, MENU = 10, BUTTONS = 11;
    static final int VERTICAL_FOV = 0, EYE_HEIGHT = 1, REACH = 2, LEFT_STICK_USE = 3, REFRESH_RATE = 4,
            ARM_LENGTH = 5, BARE_HANDS = 6, SEES_ROOM = 7, HEADSET = 8, REMOTE = 9, THROW_STRENGTH = 10, TAKES_ARROW = 11,
            CROUCH_TO = 12, LEAN_BY = 13, FOCUS = 14, STANCE = 15, FINGER_HOLDS = 16, HAND_TILT = 17, SIGHTS = 18, MAIN_HAND = 19,
            BLADE_UP = 20, BEAM_UP = 21, SMALL_BY = 22, MARKS = 23;
    static final int STICK_GAME = 0, STICK_WALKS = 1, STICK_SWINGS_ARMS = 2;
    static boolean vibration;

    /** Whoever is moved: the player in the game, or the figure. */
    static final class Rig {
        final float[] buttons = new float[BUTTONS], settings = new float[32];
        final float[][] sticks = new float[2][2];
        final boolean[] held = new boolean[2], arms = new boolean[2], blades = new boolean[2], turned = new boolean[2];
        final Map<String, Integer> moves = new TreeMap<>();  // that were begun and not ended, with the hand
        final List<String> did = new ArrayList<>();
        private PrintWriter to;
        private BufferedReader from;

        void clear() {
            Arrays.fill(buttons, 0);
            for (float[] stick : sticks) Arrays.fill(stick, 0);
            for (boolean[] one : new boolean[][] {held, arms, blades, turned}) Arrays.fill(one, false);
            moves.clear();
            did.clear();
        }
        void say(String line) {
            did.add(line);
            if (!real) return;
            if (to == null) try {
                Process process = new ProcessBuilder(System.getProperty("rig").split("\\|")).redirectError(ProcessBuilder.Redirect.INHERIT).start();
                to = new PrintWriter(new OutputStreamWriter(process.getOutputStream(), "US-ASCII"));
                from = new BufferedReader(new InputStreamReader(process.getInputStream(), "US-ASCII"));
            } catch (IOException e) {
                throw new IllegalStateException(e);
            }
            to.print(line + "\n");
        }
        String ask(String line) {
            say(line);
            to.flush();
            try {
                String out = from.readLine();
                if (out == null) throw new IllegalStateException("the rig ended at: " + line);
                return out;
            } catch (IOException e) {
                throw new IllegalStateException(e);
            }
        }
        float number(String line, float without) {
            if (real) return Float.parseFloat(ask(line));
            did.add(line);
            return without;
        }
    }
    static final Rig GAME = new Rig(), FIGURE = new Rig();
    static boolean real, tries;  // real: with the rig. Random fingers do without: they come much faster
    static Rig now() { return tries ? FIGURE : GAME; }
    private static void say(String what, Object... with) {
        StringBuilder line = new StringBuilder(what);
        for (Object one : with) line.append(' ').append(one);
        now().say(line.toString());
    }

    private static final Map<String, Integer> NUMBERS = new HashMap<>();
    private static final List<String> NAMES = new ArrayList<>();
    static int move(String name) {
        return NUMBERS.computeIfAbsent(name, key -> {
            boolean was = real;
            real = true;
            int number = Math.round(now().number("move " + key, -1));
            real = was;
            while (number >= NAMES.size()) NAMES.add("");
            if (number >= 0) NAMES.set(number, key);
            return number;
        });
    }
    static boolean load(android.content.Context context) { return true; }
    static void look(float yaw, float pitch) { say("look", yaw, pitch); }
    static void button(int source, int button, float value) {
        now().buttons[button] = value;
        say("button", source, button, value);
    }
    static void stick(int source, int hand, float x, float y) {
        now().sticks[hand] = new float[] {x, y};
        say("stick", source, hand, x, y);
    }
    static void hold(int hand, float x, float y) {
        now().held[hand] = true;
        say("hold", hand, x, y);
    }
    static void release(int hand) {
        now().held[hand] = false;
        say("release", hand);
    }
    static void reach(int hand, float x, float y) {
        now().arms[hand] = true;
        say("reach", hand, x, y);
    }
    static void poke(float x, float y) { say("poke", x, y); }
    static void pull(int hand, float across, float up) { say("pull", hand, across, up); }
    static void let(int hand) {
        now().arms[hand] = false;
        say("let", hand);
    }
    static int begin(int move, int hand) {
        if (Doing.lasts(NAMES.get(move))) now().moves.put(NAMES.get(move) + hand, hand);
        // Without the rig: pockets take or put away, as rig.cpp's after() has it.
        int grip = hand == 0 ? LEFT_GRIP : RIGHT_GRIP, changes = " hip other_hip belt chest shoulder other_shoulder back floor head ".contains(" " + NAMES.get(move) + " ") ? now().buttons[grip] > 0.5f ? 1 << hand : 4 << hand : 0;
        return Math.round(now().number("begin " + move + " " + hand, changes));
    }
    static int end(int move, int hand, float x, float y) {
        boolean throwsIt = now().moves.remove(NAMES.get(move) + hand) != null && " throw bow underarm toss dart disc basket ".contains(" " + NAMES.get(move) + " ");
        return Math.round(now().number("end " + move + " " + hand + " " + x + " " + y, throwsIt ? 1 << hand : 0));
    }
    static void cancel(int move, int hand) {
        now().moves.remove(NAMES.get(move) + hand);
        say("cancel", move, hand);
    }
    static float busy(int move, int hand) { return now().number("busy " + move + " " + hand, 0); }
    static boolean goes(int move) { return now().number("goes " + move, 0) != 0; }
    static float charges(int move) { return now().number("charges " + move, 0.7f); }
    static void drop() {
        now().moves.keySet().removeIf(name -> !name.startsWith("crouch") && !name.startsWith("lie") && !name.startsWith("look_back"));
        Arrays.fill(now().blades, false);
        Arrays.fill(now().turned, false);
        say("drop");
    }
    static void guide(float x, float y) { say("guide", x, y); }
    static void stroke(int hand, float x, float y, float wayX, float wayY) {
        now().blades[hand] = true;
        say("stroke", hand, x, y, wayX, wayY);
    }
    static void restBlade(int hand) {
        now().blades[hand] = false;
        say("restBlade", hand);
    }
    static void lean(float side) { say("lean", side); }
    static void letAll() {
        now().clear();
        say("letAll");
    }
    static void tries(boolean on) {
        tries = on;
        if (on) letAll();
    }
    static void pose(float[] out) {}
    static void turn(int hand, float x, float y, float z) {
        now().turned[hand] = true;
        say("turn", hand, x, y, z);
    }
    static void straighten(int hand) {
        now().turned[hand] = false;
        say("straighten", hand);
    }
    static void tap(float x, float y) { say("tap", x, y); }
    static void recenter() { say("recenter"); }
    static void set(int setting, float value) {
        now().settings[setting] = value;
        say("set", setting, value);
    }
}
