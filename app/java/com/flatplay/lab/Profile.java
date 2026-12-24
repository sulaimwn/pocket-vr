// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.util.ArrayList;
import java.util.EnumMap;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * How a kind of game is played on the screen: the player's own buttons and what
 * they do, which of the controllers' buttons are there, and how hands and sticks
 * behave. It is plain text, one thing a line, so that players can send each other
 * theirs; what comes from others is only ever read as this. Uses only java.*.
 */
final class Profile {
    private static final String FIRST = "Pocket VR controls 1";
    static final int MOST_PADS = 30, MOST_STEPS = 20, LONGEST = 40, LONGEST_STEP = 5000, MOST_TAPES = 6, LONGEST_TAPE = 40_000;

    /** What a finger does on a button. */
    enum Gesture {
        TAP, HOLD, UP, DOWN, LEFT, RIGHT, SWIPE;  // SWIPE: any way, and the move goes that way
        final String word = name().toLowerCase(Locale.ROOT);
    }

    /** One thing a button does: which hand, and for how long if it is one of several. */
    static final class Step {
        static final String[] HANDS = {"main", "other", "left", "right", "turns"};
        final Doing doing;
        final String tape;  // of a recording instead
        String hand;        // one of HANDS
        int millis;         // 0: as long as the button is held, or as it takes

        Step(Doing doing, String hand, int millis) {
            this.doing = doing;
            this.hand = hand;
            this.millis = millis;
            tape = null;
        }
        Step(String tape) {
            this.tape = tape;
            doing = null;
            hand = HANDS[0];
        }

        static Step read(String text) {
            String[] words = text.trim().split("\\s+");
            if (words[0].startsWith("tape:")) return new Step(id(words[0].substring(5)));
            int at = words[0].indexOf('@');
            Doing doing = Doing.of(at < 0 ? words[0] : words[0].substring(0, at));
            if (doing == null) return null;
            String hand = at < 0 ? "" : words[0].substring(at + 1);
            boolean known = false;
            for (String one : HANDS) known |= one.equals(hand);
            int millis = words.length > 1 ? (int) number(words[1], 0, 0, LONGEST_STEP) : 0;
            return new Step(doing, known ? hand : doing.turns ? "turns" : HANDS[0], millis);
        }
        @Override public String toString() {
            if (tape != null) return "tape:" + tape;
            boolean usual = hand.equals(doing.turns ? "turns" : HANDS[0]) || !doing.handed();
            return doing.id + (usual ? "" : "@" + hand) + (millis > 0 ? " " + millis : "");
        }
    }

    /** Several of these one after the other are a combo. */
    static final class Action {
        final List<Step> steps = new ArrayList<>();

        static Action read(String text) {
            Action out = new Action();
            for (String one : text.split(">")) {
                Step step = Step.read(one);
                if (step != null && out.steps.size() < MOST_STEPS) out.steps.add(step);
            }
            return out.steps.isEmpty() ? null : out;
        }
        static Action of(Doing doing) {
            Action out = new Action();
            out.steps.add(new Step(doing, doing.turns ? "turns" : Step.HANDS[0], 0));
            return out;
        }
        boolean single() { return steps.size() == 1; }
        Doing first() { return steps.get(0).doing; }
        /** What stands for all of it on a button: the first thing that has a picture. Null for a recording. */
        Doing shown() {
            for (Step step : steps) if (step.doing != null && !step.doing.face.isEmpty()) return step.doing;
            return first();
        }
        /** Whether it goes on for as long as the button is held. */
        boolean lasts() {
            Step last = steps.get(steps.size() - 1);
            return last.doing != null && last.doing.how != Doing.How.ONCE && last.millis == 0;
        }
        @Override public String toString() {
            StringBuilder out = new StringBuilder();
            for (Step step : steps) out.append(out.length() == 0 ? "" : " > ").append(step);
            return out.toString();
        }
    }

    /** Where a control is: from a corner or the middle in dp, y from the bottom or, less than 0, from the top; or as parts of the screen. */
    static final class Place {
        static final String FREE = "free";
        String side = "right";
        float x, y;

        Place(String side, float x, float y) {
            this.side = side;
            this.x = x;
            this.y = y;
        }
        static Place read(String text) {
            String[] words = text.trim().split("\\s+");
            if (words.length < 3) return null;
            boolean free = words[0].equals(FREE);
            if (!free && !words[0].equals("left") && !words[0].equals("right") && !words[0].equals("middle")) return null;
            float most = free ? 1 : 2000, least = free ? 0 : -2000;
            return new Place(words[0], number(words[1], 0, least, most), number(words[2], 0, least, most));
        }
        @Override public String toString() { return side + " " + trim(x) + " " + trim(y); }
    }

    /** A button of the player's. */
    static final class Pad {
        final String id;
        String name = "", face = "";
        Place at;                                   // null: where there is room (Layout)
        float size = SMALL;                         // dp from its middle to its edge
        final Map<Gesture, Action> does = new EnumMap<>(Gesture.class);
        boolean stays;                              // one tap keeps it on until the next
        boolean always;                             // it is there also while the others are hidden
        String key = "";                            // one of KEYS: does the same
        static final float SMALL = 26, WIDE = 42;

        Pad(String id) { this.id = id; }

        Action does(Gesture gesture) { return does.get(gesture); }
        /** It only knows a press: that begins at once, and lasts as long as the finger does. */
        boolean simple() { return does.size() == 1 && does.containsKey(Gesture.TAP); }
        boolean swiped() {
            for (Gesture gesture : does.keySet()) if (gesture != Gesture.TAP && gesture != Gesture.HOLD) return true;
            return false;
        }
        /** What it is called when the player gave it no name. */
        String label() {
            if (!name.isEmpty()) return name;
            Action main = main();
            return main == null ? "" : main.shown() == null ? "Recorded" : main.shown().name;
        }
        String icon() {
            if (!face.isEmpty()) return face;
            Action main = main();
            return main == null ? "" : main.shown() == null ? "\u23FA\uFE0F" : main.shown().face;
        }
        private Action main() {
            for (Gesture gesture : new Gesture[] {Gesture.TAP, Gesture.SWIPE, Gesture.HOLD, Gesture.UP, Gesture.LEFT, Gesture.RIGHT, Gesture.DOWN})
                if (does.get(gesture) != null) return does.get(gesture);
            return null;
        }
    }

    /** Buttons of the phone and of a gamepad that games on a headset know nothing of, and shaking it. */
    static final String[] KEYS = {"", "volume_up", "volume_down", "dpad_up", "dpad_down", "dpad_left", "dpad_right", "shake"},
            KEY_NAMES = {"nothing else", "Volume up", "Volume down", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "shaking the phone"};

    // How hands and sticks behave, and the usual choice. PhoneSettings reads them; what the player changes for one game goes before.
    static final String START = "start", CLIMBS = "climbs", STICK = "stick", GRIPS = "grips", STANCE = "stance", FINGER = "finger", FOCUS = "focus", ARM = "arm",
            CROSSHAIR = "crosshair", TILT = "tilt", CROUCH = "crouch", LEAN = "lean", SLOW = "slow", PADS = "pads", SMALL = "small", BLADE = "blade", ONE = "one";
    // What a finger does where the hands are on the screen (rig.h's FingerHolds).
    static final int MOVES_HAND = 0, MOVES_BLADE = 1, SWINGS = 2, SPINS = 3, SHOOTS = 4;
    private static final String[][] USUAL = {{START, "look", "hands"}, {CLIMBS, "no", "yes"}, {STICK, "game", "walks", "arms"}, {GRIPS, "tap", "hold"},
            {STANCE, "relaxed", "guard", "blades", "gun"}, {FINGER, "hand", "blade", "swing", "spin", "gun"}, {SMALL, "usual", "trigger", "grip"}, {ONE, "no", "yes"}, {CROSSHAIR, "no", "yes"}, {TILT, "no", "yes"}, {PADS, "shown", "hidden"}};
    private static final Object[][] NUMBERS = {{FOCUS, 4f, 1f, 50f}, {ARM, 0f, 0f, 1.5f}, {CROUCH, 0.6f, 0.25f, 0.95f}, {LEAN, 0.35f, 0f, 0.8f}, {SLOW, 0.5f, 0.1f, 1f}, {BLADE, 45f, -30f, 90f}};

    String id;               // of its file, or a built-in one's word
    String name = "", face = "\uD83C\uDFAE", about = "";
    String like = "";        // the built-in one it began as
    final boolean builtIn;
    private final Map<String, String> choices = new LinkedHashMap<>();  // only those that are not the usual ones
    final Set<String> hidden = new LinkedHashSet<>();         // controls of the app's own that are not there
    final Map<String, Place> moved = new LinkedHashMap<>();   // and those that are somewhere else
    final Map<String, Float> sized = new LinkedHashMap<>();   // or larger or smaller, times
    final List<Pad> pads = new ArrayList<>();
    final Map<String, String> tapes = new LinkedHashMap<>();  // what was recorded (Tape)

    Profile(String id, boolean builtIn) {
        this.id = id;
        this.builtIn = builtIn;
    }

    // --- Choices -----------------------------------------------------------------------
    static String[] ways(String key) {
        for (String[] one : USUAL) if (one[0].equals(key)) return one;
        return null;
    }
    private static Object[] range(String key) {
        for (Object[] one : NUMBERS) if (one[0].equals(key)) return one;
        return null;
    }
    /** Which of its ways it is, from 0, the usual one. */
    int way(String key) {
        String[] ways = ways(key);
        String chosen = choices.get(key);
        if (chosen != null) for (int i = 1; i < ways.length; i++) if (ways[i].equals(chosen)) return i - 1;
        return 0;
    }
    boolean on(String key) { return way(key) == 1; }
    float number(String key) {
        Object[] range = range(key);
        return number(choices.get(key), (Float) range[1], (Float) range[2], (Float) range[3]);
    }
    void choose(String key, int way) {
        if (way == 0) choices.remove(key);
        else choices.put(key, ways(key)[way + 1]);
    }
    void choose(String key, float value) {
        if (Math.abs(value - (Float) range(key)[1]) < 1e-4f) choices.remove(key);
        else choices.put(key, trim(value));
    }

    Pad pad(String id) {
        for (Pad pad : pads) if (pad.id.equals(id)) return pad;
        return null;
    }
    /** A new one with a name of its own, at the end of the list; null when there are too many. */
    Pad add(Action action) {
        if (pads.size() >= MOST_PADS) return null;
        int n = pads.size() + 1;
        while (pad("p" + n) != null) n++;
        Pad pad = new Pad("p" + n);
        pad.does.put(Gesture.TAP, action);
        pad.stays = action.single() && action.first() != null && action.first().stays;
        pad.always = on(PADS);  // where the others only come with Moves, a new one would seem to be lost
        pads.add(pad);
        return pad;
    }

    // --- As text -----------------------------------------------------------------------
    /** Null when the text is something else. */
    static Profile read(String id, String text, boolean builtIn) {
        String[] lines = text.replace("\uFEFF", "").split("\r\n|[\r\n]");
        int at = 0;
        while (at < lines.length && lines[at].trim().isEmpty()) at++;  // a message may begin with some
        if (at == lines.length || !lines[at].trim().equals(FIRST)) return null;
        Profile out = new Profile(id, builtIn);
        Pad pad = null;
        for (at++; at < lines.length; at++) {
            String line = lines[at].trim();
            if (line.isEmpty() || line.startsWith("#")) continue;
            int space = line.indexOf(' ');
            String key = space < 0 ? line : line.substring(0, space), value = space < 0 ? "" : line.substring(space + 1).trim();
            if (key.equals("button")) {
                String its = id(value);
                pad = its.isEmpty() || out.pads.size() >= MOST_PADS || out.pad(its) != null ? null : new Pad(its);
                if (pad == null) pad = new Pad("dropped");  // its lines belong to nobody
                else out.pads.add(pad);
            } else if (pad != null) out.read(pad, key, value);
            else out.read(key, value);
        }
        out.pads.removeIf(one -> one.does.isEmpty());
        return out;
    }

    private void read(String key, String value) {
        switch (key) {
            case "name": name = line(value); return;
            case "icon": face = icon(value); return;
            case "about": about = value.length() > 160 ? value.substring(0, 160) : value; return;
            case "like": like = id(value); return;
            case "hide":
                for (String one : value.split("\\s+")) if (Layout.own(one) != null) hidden.add(one);
                return;
            case "put": case "scale": {
                int space = value.indexOf(' ');
                String control = space < 0 ? value : value.substring(0, space), rest = space < 0 ? "" : value.substring(space + 1);
                if (Layout.own(control) == null) return;
                if (key.equals("scale")) sized.put(control, number(rest, 1, 0.5f, 2.5f));
                else {
                    Place place = Place.read(rest);
                    if (place != null) moved.put(control, place);
                }
                return;
            }
            case "tape": {
                int space = value.indexOf(' ');
                String its = space < 0 ? "" : id(value.substring(0, space));
                if (!its.isEmpty() && tapes.size() < MOST_TAPES && value.length() < LONGEST_TAPE) tapes.put(its, value.substring(space + 1).trim());
                return;
            }
            default:
                String[] ways = ways(key);
                if (ways != null) {
                    for (int i = 1; i < ways.length; i++) if (ways[i].equals(value)) choose(key, i - 1);
                } else if (range(key) != null) choices.put(key, value);  // number() keeps it within reason
        }
    }

    private void read(Pad pad, String key, String value) {
        switch (key) {
            case "name": pad.name = line(value); return;
            case "icon": pad.face = icon(value); return;
            case "at": pad.at = Place.read(value); return;
            case "size": pad.size = number(value, Pad.SMALL, 14, 90); return;
            case "stays": pad.stays = !value.equals("no"); return;
            case "always": pad.always = !value.equals("no"); return;
            case "key":
                for (String one : KEYS) if (one.equals(value)) pad.key = one;
                return;
            default:
                for (Gesture gesture : Gesture.values()) if (gesture.word.equals(key)) {
                    Action action = Action.read(value);
                    if (action != null) pad.does.put(gesture, action);
                }
        }
    }

    String text() {
        StringBuilder out = new StringBuilder(FIRST).append('\n');
        line(out, "name", name);
        line(out, "icon", face);
        line(out, "about", about);
        line(out, "like", like);
        choices.forEach((key, value) -> line(out, key, value));
        line(out, "hide", String.join(" ", hidden));
        moved.forEach((control, place) -> line(out, "put", control + " " + place));
        sized.forEach((control, size) -> line(out, "scale", control + " " + trim(size)));
        tapes.forEach((tape, data) -> line(out, "tape", tape + " " + data));
        for (Pad pad : pads) {
            out.append('\n');
            line(out, "button", pad.id);
            line(out, "name", pad.name);
            line(out, "icon", pad.face);
            if (pad.at != null) line(out, "at", pad.at.toString());
            if (pad.size != Pad.SMALL) line(out, "size", trim(pad.size));
            pad.does.forEach((gesture, action) -> line(out, gesture.word, action.toString()));
            if (pad.stays) line(out, "stays", "yes");
            if (pad.always) line(out, "always", "yes");
            line(out, "key", pad.key);
        }
        return out.toString();
    }
    private static void line(StringBuilder out, String key, String value) {
        if (!value.isEmpty()) out.append(key).append(' ').append(value).append('\n');
    }

    /** The same under another name, for the player to change. */
    Profile copy(String id, String name) {
        Profile out = read(id, text(), false);
        out.name = line(name);
        if (builtIn) out.like = this.id;
        return out;
    }

    // --- What others write is made harmless ----------------------------------------------
    static String line(String text) {
        String out = text.replaceAll("[\\p{Cntrl}\u2028\u2029]+", " ").trim();
        return out.length() > LONGEST ? out.substring(0, Character.isHighSurrogate(out.charAt(LONGEST - 1)) ? LONGEST - 1 : LONGEST).trim() : out;
    }
    // An emoji may be several characters long; a word of a few letters does, too.
    static String icon(String text) {
        String out = line(text);
        return out.length() <= 12 ? out : out.substring(0, out.offsetByCodePoints(0, 2));
    }
    static String id(String text) { return text.toLowerCase(Locale.ROOT).replaceAll("[^a-z0-9_-]", "").replaceAll("^(.{40}).*", "$1"); }
    static float number(String text, float usual, float least, float most) {
        try {
            float value = Float.parseFloat(text);
            return Float.isNaN(value) ? usual : Math.max(least, Math.min(most, value));
        } catch (NumberFormatException | NullPointerException none) {
            return usual;
        }
    }
    private static String trim(float value) {
        String out = String.format(Locale.ROOT, "%.4f", value).replaceAll("0+$", "").replaceAll("\\.$", "");
        return out.equals("-0") ? "0" : out;
    }
}
