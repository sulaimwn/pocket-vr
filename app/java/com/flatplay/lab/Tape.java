// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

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
    private static final int[] NUMBERS = {2, 2, 3, 3, 1, 3, 3, 1, 2, 2, 1, 2, 1, 4, 1, 2, 5, 1};
    static final int LONGEST = 12_000;  // milliseconds
    private static final int MOST = 1500;

    private static final class Event {
        int at;
        char what;
        float[] with;
        String move = "";
    }
    private final List<Event> events = new ArrayList<>();
    private int next;

    void add(int at, char what, String move, float... with) {
        if (at > LONGEST || events.size() >= MOST) return;
        // A finger that moves says so more often than is needed: the last one counts.
        Event last = events.isEmpty() ? null : events.get(events.size() - 1);
        if (last != null && last.what == what && at - last.at < 14) {
            if ((what == 'h' || what == 's') && last.with[0] == with[0]) {
                last.with = with;
                return;
            }
            if (what == 'l' || what == 'p' && last.with[0] == with[0] || what == 'w' && last.with[0] == with[0]) {
                for (int i = what == 'l' ? 0 : 1; i < with.length; i++) last.with[i] += with[i];
                return;
            }
        }
        Event event = new Event();
        event.at = at;
        event.what = what;
        event.with = with;
        event.move = move;
        events.add(event);
    }

    boolean isEmpty() { return events.isEmpty(); }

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
                String number = String.format(Locale.ROOT, "%.4f", event.with[i]).replaceAll("\\.?0+$", "");
                out.append(i == 0 ? "" : ",").append(number.equals("-0") ? "0" : number);
            }
        }
        return out.toString();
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
