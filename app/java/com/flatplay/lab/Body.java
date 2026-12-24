// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.os.SystemClock;

import java.util.HashMap;
import java.util.Map;
import java.util.Set;

/**
 * What the touch controls do to the player that the phone stands in for (PhoneRuntime),
 * also when several of them press the same button. It can be recorded (Tape).
 */
final class Body implements Tape.Player {
    private final int[] pressed = new int[PhoneRuntime.BUTTONS];
    private final Map<String, Integer> begun = new HashMap<>();  // movements that go on, by the hand that leads them
    private Tape tape;
    private Tape.Held held;  // since the recording began
    private long since;

    void press(int button, boolean on) {
        pressed[button] = Math.max(0, pressed[button] + (on ? 1 : -1));
        if (pressed[button] != (on ? 1 : 0)) return;  // another one holds it
        PhoneRuntime.button(PhoneRuntime.TOUCH, button, on ? 1 : 0);
        note('b', "", button, on ? 1 : 0);
    }
    boolean presses(int button) { return pressed[button] > 0; }
    void look(float yaw, float pitch) {
        PhoneRuntime.look(yaw, pitch);
        note('l', "", yaw, pitch);
    }
    void stick(int hand, float x, float y) {
        PhoneRuntime.stick(PhoneRuntime.TOUCH, hand, x, y);
        note('s', "", hand, x, y);
    }
    void hold(int hand, float x, float y) {
        PhoneRuntime.hold(hand, x, y);
        note('h', "", hand, x, y);
    }
    void release(int hand) {
        PhoneRuntime.release(hand);
        note('r', "", hand);
    }
    void reach(int hand, float x, float y) {
        PhoneRuntime.reach(hand, x, y);
        note('e', "", hand, x, y);
    }
    void pull(int hand, float across, float up) {
        PhoneRuntime.pull(hand, across, up);
        note('p', "", hand, across, up);
    }
    void let(int hand) {
        PhoneRuntime.let(hand);
        note('d', "", hand);
    }
    void poke(float x, float y) {
        PhoneRuntime.poke(x, y);
        note('k', "", x, y);
    }
    void tap(float x, float y) {
        PhoneRuntime.tap(x, y);
        note('t', "", x, y);
    }
    // Two buttons may do the same: it ends with the last one.
    int begin(String move, int hand) {
        if (Doing.lasts(move) && begun.merge(move + hand, 1, Integer::sum) > 1) return 0;
        note('m', move, hand);
        int number = PhoneRuntime.move(move);
        return number < 0 ? 0 : PhoneRuntime.begin(number, hand);
    }
    private boolean another(String move, int hand) {
        Integer count = begun.get(move + hand);
        if (count != null && count > 1) begun.put(move + hand, count - 1);
        else begun.remove(move + hand);
        return count != null && count > 1;
    }
    int end(String move, int hand, float x, float y) {
        if (another(move, hand)) return 0;
        note('n', move, hand, x, y);
        int number = PhoneRuntime.move(move);
        return number < 0 ? 0 : PhoneRuntime.end(number, hand, x, y);
    }
    /** As if it had not begun: nothing is thrown. */
    void cancel(String move, int hand) {
        if (another(move, hand)) return;
        note('c', move, hand);
        int number = PhoneRuntime.move(move);
        if (number >= 0) PhoneRuntime.cancel(number, hand);
    }
    void turn(int hand, float x, float y, float z) {
        PhoneRuntime.turn(hand, x, y, z);
        note('w', "", hand, x, y, z);
    }
    void straighten(int hand) {
        PhoneRuntime.straighten(hand);
        note('v', "", hand);
    }
    void guide(float x, float y) {
        PhoneRuntime.guide(x, y);
        note('g', "", x, y);
    }
    void stroke(int hand, float x, float y, float wayX, float wayY) {
        PhoneRuntime.stroke(hand, x, y, wayX, wayY);
        note('q', "", hand, x, y, wayX, wayY);
    }
    void restBlade(int hand) {
        PhoneRuntime.restBlade(hand);
        note('z', "", hand);
    }

    /** Nothing is held any more, but for these buttons. */
    void letGo(Set<Integer> but) {
        for (int i = 0; i < pressed.length; i++) {
            pressed[i] = but.contains(i) ? 1 : 0;
            if (pressed[i] == 0) PhoneRuntime.button(PhoneRuntime.TOUCH, i, 0);
        }
        for (int hand = 0; hand < 2; hand++) {
            PhoneRuntime.stick(PhoneRuntime.TOUCH, hand, 0, 0);
            PhoneRuntime.release(hand);
            PhoneRuntime.let(hand);
        }
        PhoneRuntime.drop();
        PhoneRuntime.lean(0);
    }

    // --- Recording -----------------------------------------------------------------------
    private void note(char what, String move, float... with) {
        if (tape == null || recorded() > Tape.LONGEST) return;
        tape.add(recorded(), what, move, with);
        held.note(what, with, move);
    }
    void record() {
        tape = new Tape();
        held = new Tape.Held();
        since = SystemClock.uptimeMillis();
    }
    boolean recording() { return tape != null; }
    /** Milliseconds of it so far. */
    int recorded() { return tape == null ? 0 : (int) (SystemClock.uptimeMillis() - since); }
    /** What is still held or pushed ends with it; only a closed hand stays closed (Acts). */
    Tape stop() {
        Tape out = tape;
        int end = Math.min(Tape.LONGEST, recorded());
        tape = null;
        if (out == null) return null;
        held.end(false, (what, with, move) -> {
            if (what != 'b' || with[0] != PhoneRuntime.LEFT_GRIP && with[0] != PhoneRuntime.RIGHT_GRIP) out.add(end, what, move, with);
        });
        out.trim();
        return out;
    }

    /** One thing of a recording again. The hands that a move opens or closes were noted with their buttons. */
    @Override public void play(char what, float[] with, String move) {
        int first = with.length == 0 ? 0 : Math.max(0, Math.round(with[0])), hand = Math.min(1, first);
        switch (what) {
            case 'l': look(with[0], with[1]); break;
            case 'b': if (first < pressed.length) press(first, with[1] > 0.5f); break;
            case 's': stick(hand, with[1], with[2]); break;
            case 'h': hold(hand, with[1], with[2]); break;
            case 'r': release(hand); break;
            case 'e': reach(hand, with[1], with[2]); break;
            case 'p': pull(hand, with[1], with[2]); break;
            case 'd': let(hand); break;
            case 'k': poke(with[0], with[1]); break;
            case 't': tap(with[0], with[1]); break;
            case 'm': begin(move, hand); break;
            case 'n': end(move, hand, with[1], with[2]); break;
            case 'c': cancel(move, hand); break;
            case 'w': turn(hand, with[1], with[2], with[3]); break;
            case 'v': straighten(hand); break;
            case 'g': guide(with[0], with[1]); break;
            case 'q': stroke(hand, with[1], with[2], with[3], with[4]); break;
            case 'z': restBlade(hand); break;
            default: break;
        }
    }
}
