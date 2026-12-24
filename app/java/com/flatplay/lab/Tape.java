// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * What the player did with the controls for a few seconds, to be done again by one
 * button. As text it is "milliseconds what numbers" for each thing, with a ";"
 * between them. Uses only java.*.
 */
final class Tape {
    /** What can be recorded: each has a letter, and so many numbers. */
    interface Player {
        void play(char what, float[] with, String move);
    }
    // look, button, stick, hold, release, reach, pull, let, poke, tap, begin a move, end it, cancel it, wrist, straighten, wheel,
    // a blade's stroke, its end
    private static final String WHATS = "lbshrepdktmncwvgqz", NAMED = "mnc";
    private static final int[] NUMBERS = {2, 2, 3, 3, 1, 3, 3, 1, 2, 2, 1, 3, 1, 4, 1, 2, 5, 1};
    // Of these the last one counts; those are added up. The first number is a hand in most.
    private static final String WHERE = "hsg", HOW_FAR = "lpw", NO_HAND = "lg";
    static final int LONGEST = 12_000;  // milliseconds
    private static final int MOST = 2000, TOGETHER = 25;

    private static final class Event {
        int at;
        char what;
        float[] with;
        String move = "";
    }
    private final List<Event> events = new ArrayList<>();
    private int next;

    void add(int at, char what, String move, float... with) {
        // A finger that moves says so more often than is needed, and several do it in turn.
        boolean where = WHERE.indexOf(what) >= 0, far = HOW_FAR.indexOf(what) >= 0;
        for (int i = events.size() - 1; i >= 0 && (where || far); i--) {
            Event last = events.get(i);
            if (at - last.at >= TOGETHER || WHERE.indexOf(last.what) < 0 && HOW_FAR.indexOf(last.what) < 0) break;
            boolean handed = NO_HAND.indexOf(what) < 0;
            if (last.what != what || handed && last.with[0] != with[0]) continue;
            for (int n = handed ? 1 : 0; n < with.length; n++) last.with[n] = far ? last.with[n] + with[n] : with[n];
            return;
        }
        if (events.size() >= MOST) {
            full = true;
            return;
        }
        Event event = new Event();
        event.at = at;
        event.what = what;
        event.with = with;
        event.move = move;
        events.add(event);
    }

    boolean isEmpty() { return events.isEmpty(); }
    /** More was done than it can hold. */
    boolean full() { return full; }
    private boolean full;

    /** Without the time before the first thing. */
    void trim() {
        if (events.isEmpty()) return;
        int first = events.get(0).at;
        for (Event event : events) event.at -= first;
    }

    /** Plays what is due by now; false when that was the last of it. */
    boolean play(int now, Player player) {
        while (next < events.size() && events.get(next).at <= now) {
            Event event = events.get(next++);
            player.play(event.what, event.with, event.move);
        }
        return next < events.size();
    }

    /** How long it is, in milliseconds. */
    int length() { return events.isEmpty() ? 0 : events.get(events.size() - 1).at; }

    @Override public String toString() {
        StringBuilder out = new StringBuilder();
        for (Event event : events) {
            if (out.length() > 0) out.append(';');
            out.append(event.at).append(event.what);
            if (!event.move.isEmpty()) out.append(event.move).append(' ');
            for (int i = 0; i < event.with.length; i++) {
                String number = String.format(Locale.ROOT, HOW_FAR.indexOf(event.what) >= 0 ? "%.4f" : "%.3f", event.with[i]).replaceAll("\\.?0+$", "");
                out.append(i == 0 ? "" : ",").append(number.equals("-0") ? "0" : number);
            }
        }
        return out.toString();
    }

    /** What is held, pushed or begun by now, to end it when a recording ends or is cut short. */
    static final class Held {
        private static final class End {
            final char what;
            final float[] with;
            final String move;
            End(char what, String move, float... with) {
                this.what = what;
                this.with = with;
                this.move = move;
            }
        }
        private final Map<String, End> ends = new LinkedHashMap<>();  // by what they end

        boolean presses(int button) { return ends.containsKey("b" + button); }
        void note(char what, float[] with, String move) {
            int first = with.length == 0 ? 0 : Math.round(with[0]);
            switch (what) {
                case 'b': keep("b" + first, with[1] > 0.5f ? new End('b', "", first, 0) : null); break;
                case 's': keep("s" + first, with[1] != 0 || with[2] != 0 ? new End('s', "", first, 0, 0) : null); break;
                case 'g': keep("g", with[0] != 0 || with[1] != 0 ? new End('g', "", 0, 0) : null); break;
                case 'h': keep("h" + first, new End('r', "", first)); break;
                case 'r': keep("h" + first, null); break;
                case 'e': keep("e" + first, new End('d', "", first)); break;
                case 'd': keep("e" + first, null); break;
                case 'q': keep("q" + first, new End('z', "", first)); break;
                case 'z': keep("q" + first, null); break;
                case 'w': keep("w" + first, new End('v', "", first)); break;
                case 'v': keep("w" + first, null); break;
                case 'm': if (Doing.lasts(move)) keep("m" + move + first, new End('n', move, first, 0, 0)); break;
                case 'n': case 'c': keep("m" + move + first, null); break;
                default: break;
            }
        }
        private void keep(String what, End end) {
            if (end == null) ends.remove(what);
            else ends.putIfAbsent(what, end);
        }
        /** Ends all of it. When it is cut short, what was drawn back is not thrown. */
        void end(boolean cut, Player player) {
            List<End> all = new ArrayList<>(ends.values());
            ends.clear();
            for (End one : all)
                if (cut && one.what == 'n') player.play('c', new float[] {one.with[0]}, one.move);
                else player.play(one.what, one.with, one.move);
        }
    }

    /** What cannot be read is left out: it may come from anyone. */
    static Tape read(String text) {
        Tape out = new Tape();
        int before = 0;
        for (String one : text.split(";")) {
            int letter = 0;
            while (letter < one.length() && Character.isDigit(one.charAt(letter))) letter++;
            if (letter == 0 || letter > 6 || letter >= one.length()) continue;
            int kind = WHATS.indexOf(one.charAt(letter));
            if (kind < 0) continue;
            Event event = new Event();
            event.at = Math.max(before, Integer.parseInt(one.substring(0, letter)));
            event.what = one.charAt(letter);
            String rest = one.substring(letter + 1);
            if (NAMED.indexOf(event.what) >= 0) {
                int space = rest.indexOf(' ');
                if (space < 0) continue;
                event.move = Profile.id(rest.substring(0, space));
                rest = rest.substring(space + 1);
            }
            String[] numbers = rest.split(",");
            if (numbers.length != NUMBERS[kind]) continue;
            event.with = new float[numbers.length];
            for (int i = 0; i < numbers.length; i++) event.with[i] = Profile.number(numbers[i], 0, -100, 100);
            if (event.at > LONGEST || out.events.size() >= MOST) break;
            before = event.at;
            out.events.add(event);
        }
        return out;
    }
}
