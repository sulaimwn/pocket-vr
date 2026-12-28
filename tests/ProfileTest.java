// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The controls' profiles without a phone, and what else needs none: which files belong to a game.
 * ProfileTest.java moves.cpp [a folder with the test game's libraries]. Compiled with the app's classes, run by any JVM.
 */
public final class ProfileTest {
    private static int checks, wrong;

    private static void check(boolean right, String what) {
        checks++;
        if (right) return;
        wrong++;
        System.out.println("FAIL " + what);
    }
    private static void same(Object seen, Object wanted, String what) { check(wanted.equals(seen), what + ": " + seen + ", not " + wanted); }

    public static void main(String[] args) throws IOException {
        moves(Files.readString(Path.of(args[0])));
        texts();
        strangers();
        tapes();
        layouts();
        store();
        guesses();
        libraries();
        files();
        archives();
        shared();
        processes();
        notes();
        if (args.length > 1) {
            check(Names.isNeeded(new File(args[1]), Names.SYSTEM), "a library that is linked with the headset's own");
            check(!Names.isNeeded(new File(args[1]), "libhzos.meta") && !Names.isNeeded(new File(args[1]), "libvrapi.so"), "and with no other");
        }
        System.out.println(checks + " checks, " + wrong + " wrong");
        if (wrong > 0) System.exit(1);
    }

    // --- A game whose screens would have several processes ---------------------------------------
    private static final String MAIN = "", SETUP = ":setup", GAME = ":game", OPTIONS = ":options";
    private static final class Screens {
        final Processes<String> all = new Processes<>();
        final java.util.Set<String> closing = new java.util.HashSet<>();
        String front;
        long now = 100_000;
        Screens opens(String screen, String process) {
            all.comes(screen, process);
            front = screen;
            return this;
        }
        Screens closes(String screen) {  // finish(): Android takes it away a little later
            closing.add(screen);
            return this;
        }
        Screens goes(String screen) {
            closes(screen).all.goes(screen, now);
            return this;
        }
        Screens plays(String screen) {
            all.plays(screen);
            return this;
        }
        Screens later(long time) {
            now += time;
            return this;
        }
        String end(boolean back, String asks, String coming) {
            Processes.End<String> end = all.ends(back, asks, closing::contains, front, coming, now);
            return end.then + (end.next == null ? "" : " " + end.next) + (end.along.isEmpty() ? "" : " without " + end.along);
        }
        String kill(String asks) { return end(true, asks, null); }
        String exit(String asks) { return end(false, asks, null); }
    }
    private static void processes() {
        // Asked by the code of a screen, or by code that says nothing of where it belongs.
        for (String asks : new String[] {MAIN, null}) {
            String how = asks == null ? ", nobody knows who asks" : "";
            Screens one = new Screens().opens("start", MAIN).opens("files", SETUP).closes("start");
            same(one.kill(asks), "STAYS files", "a set-up outlives the end of the first process" + how);
            check(one.all.isOver(MAIN) && !one.all.isOver(SETUP) && one.all.isOver(GAME), "after that all but the set-up's own begin anew" + how);
            same(one.exit(asks), "ANEW files", "and an exit right behind is the same end" + how);
            same(new Screens().opens("start", MAIN).opens("files", SETUP).closes("start").exit(asks), "ANEW files", "a set-up outlives an exit in a new process" + how);
            same(new Screens().opens("start", MAIN).closes("start").end(true, asks, SETUP), "ENDS", "one that was only called for gets a new process from Android" + how);
            same(new Screens().opens("game", MAIN).plays("game").kill(asks), "ENDS", "a game with one process ends" + how);
            Screens later = new Screens().opens("files", SETUP).opens("game", MAIN).goes("files").plays("game").later(60_000);
            same(later.kill(asks) + later.exit(asks), "ENDSENDS", "the player quits a game whose set-up is long gone" + how);
        }
        Screens soon = new Screens().opens("files", SETUP).opens("game", MAIN).goes("files").plays("game").later(1000);
        same(soon.kill(MAIN) + soon.exit(MAIN), "ENDSENDS", "a game that finds its files wrong ends, although its set-up went just now");
        same(soon.kill(SETUP), "STAYS game", "the end of that set-up is no end of the game");
        Screens menu = new Screens().opens("menu", MAIN).opens("options", OPTIONS).closes("options").opens("options again", OPTIONS);
        same(menu.kill(OPTIONS), "STAYS menu without [options again]", "a screen goes with its process, the menu stays");
        check(menu.all.isOver(OPTIONS) && menu.all.isOver(GAME) && !menu.all.isOver(MAIN), "then the options and the game need a new process, the menu does not");
        Screens launcher = new Screens().opens("launcher", MAIN).opens("game", GAME).plays("game");
        same(launcher.kill(GAME), "ANEW launcher", "an engine really ends, and its launcher opens anew");
        same(new Screens().opens("launcher", MAIN).opens("game", GAME).plays("game").exit(GAME), "ANEW launcher", "also when it exits");
        same(new Screens().opens("menu", MAIN).opens("page", OPTIONS).kill(":stranger"), "ENDS", "a process that never began here says nothing");
        Screens two = new Screens().opens("page", SETUP).opens("files", SETUP).opens("start", MAIN).closes("start");
        two.front = "files";
        same(two.kill(MAIN), "STAYS files", "of two that stay it is the one in front");
    }

    /** The notes by which the library and a game's process know of one another. */
    private static void notes() throws IOException {
        File data = Files.createTempDirectory("notes").toFile(), files = new File(data, "files");
        check(files.mkdir(), "a folder");
        Running.ask(data);
        check(Running.isAsked(data) && !Running.isAsked(data), "the library asks for one process, not for two");
        Path pid = files.toPath().resolve("game.pid");
        Files.writeString(pid, "4711");
        check(Running.repeats(data), "Android begins a process again whose screen nobody saw");
        Running.askAgain(data);
        check(!Running.isAsked(data), "the game's own call for a screen is no question of the library's");
        Running.askAgain(data);
        check(!Running.repeats(data) && Running.repeats(data), "but the next process is no repeating, once");
        for (int i = 0; i < 9; i++) Running.askAgain(data);
        Running.repeats(data);
        Running.askAgain(data);
        check(Running.repeats(data), "a game that only calls for itself does not go on for ever");
        Running.ask(data);
        Running.askAgain(data);
        check(!Running.repeats(data), "until the library asks again");
        Files.writeString(Report.of(data).toPath(), Running.IN_FRONT);
        check(!Running.repeats(data), "a game that the player saw is not repeated");
        Running.keep(data);
        check(Running.last(data) == 0 && Report.read(data).isEmpty(), "a process for nothing begins with empty notes");
        Files.writeString(pid, "4712");
        Running.giveBack(data);
        check(Running.last(data) == 4711 && Report.read(data).contains(Running.IN_FRONT), "and gives the last game's back");
        Running.keep(data);
        Running.giveBack(data);
        check(Running.last(data) == 4711, "also without notes of its own");
    }

    /** What the buttons are said to do is what the native half can do. */
    private static void moves(String source) {
        Map<String, String> known = new HashMap<>();
        Matcher found = Pattern.compile("\\{\\.name = \"(\\w+)\"([^\\n]*?)\\}(?=[, ]|$)", Pattern.MULTILINE).matcher(source);
        while (found.find()) known.put(found.group(1), found.group(2));
        check(known.size() > 60, "moves.cpp has only " + known.size() + " moves");
        List<String> asked = new ArrayList<>();
        String held = " throw slash block bow wheel flight launch crouch lie look_back ";  // those with code of their own
        for (Doing doing : Doing.all()) {
            check(!doing.name.isEmpty() && doing.name.length() <= 14 && !doing.about.isEmpty(), doing.id + " needs words");
            check(doing.group != null || doing.kind == Doing.Kind.WAIT, doing.id + " is in no group");
            check(!doing.face.isEmpty() || doing.kind == Doing.Kind.PRESS, doing.id + " has no face");
            if (doing.kind != Doing.Kind.MOVE) continue;
            asked.add(doing.move);
            String about = known.get(doing.move);
            check(about != null, doing.id + " is no move of moves.cpp");
            if (about == null) continue;
            boolean again = about.contains(".repeats ="), waits = about.contains(".waits =") || held.contains(" " + doing.move + " ");
            same(doing.how, again ? Doing.How.AGAIN : waits ? Doing.How.HELD : Doing.How.ONCE, doing.id + " lasts");
        }
        for (String move : known.keySet()) check(asked.contains(move), "no button does " + move);
    }

    /** A profile is the same after it was written and read. */
    private static void texts() {
        check(Profiles.builtIn().size() >= 10, "built-in profiles");
        // Nothing in them is misspelt: what is not understood is left out when it is read.
        for (int i = 0; i < Profiles.TEXTS.length; i++) {
            Profile one = Profiles.builtIn().get(i);
            String seen = one.text();
            for (String line : Profiles.TEXTS[i].strip().split("\n")) {
                String said = line.trim();
                check(said.equals("size 26") || seen.contains(said + "\n"), one.id + " does not understand \"" + said + "\"");
            }
        }
        for (Profile one : Profiles.builtIn()) {
            check(!one.name.isEmpty() && !one.about.isEmpty() && one.about.length() <= 160 && !one.face.isEmpty(), one.id + " needs words");
            check(!one.pads.isEmpty(), one.id + " has no buttons");
            same(Profile.read(one.id, one.text(), true).text(), one.text(), one.id + " as text");
            Profile copy = one.copy("mine", "Mine");
            check(!copy.builtIn && copy.like.equals(one.id) && copy.pads.size() == one.pads.size(), one.id + " copied");
            for (Profile.Pad pad : one.pads) {
                check(pad.at != null, one.id + "/" + pad.id + " has no place");
                check(!pad.label().isEmpty(), one.id + "/" + pad.id + " has no name");
                check(pad.stays == (pad.simple() && pad.does(Profile.Gesture.TAP).first().stays), one.id + "/" + pad.id + " stays on otherwise than usual");
            }
        }
        // Everything a profile can say.
        String all = """
            Pocket VR controls 1
            name My own \uD83D\uDE80
            icon \uD83D\uDE80
            about What it is for.
            like shooter
            start hands
            climbs yes
            stick walks
            grips hold
            stance guard
            finger blade
            crosshair yes
            tilt yes
            pads hidden
            focus 12.5
            arm 1.2
            crouch 0.5
            lean 0.4
            slow 0.3
            hide a b
            put leftStick free 0.2 0.7
            put rightStick right 100 100
            scale leftStick 1.5
            tape one 0,1,2;3
            button reload
            name Fast reload
            icon R
            at free 0.5 0.25
            size 40
            tap b 80 > wait 150 > reload@left
            hold aim
            up tape:one
            down uppercut@turns
            left hook@left
            right hook@right
            swipe slash@other
            stays yes
            always yes
            key volume_up
            """;
        Profile profile = Profile.read("x", all, false);
        Profile again = Profile.read("x", profile.text(), false);
        same(again.text(), profile.text(), "a whole profile as text");
        same(again.way(Profile.STICK), 1, "the stick walks");
        check(again.on(Profile.TILT) && again.on(Profile.CLIMBS) && again.way(Profile.STANCE) == 1, "choices");
        same(again.number(Profile.FOCUS), 12.5f, "focus");
        same(again.hidden.toString(), "[a, b]", "hidden controls");
        same(again.moved.get("leftStick").toString(), "free 0.2 0.7", "a moved control");
        same(again.sized.get("leftStick"), 1.5f, "a larger control");
        same(again.tapes.get("one"), "0,1,2;3", "a recording");
        Profile.Pad pad = again.pad("reload");
        same(pad.does(Profile.Gesture.TAP).toString(), "b 80 > wait 150 > reload@left", "a combo");
        same(pad.does.size(), 7, "gestures");
        check(!pad.simple() && pad.stays && pad.always && pad.key.equals("volume_up") && pad.size == 40, "a button");
        same(pad.does(Profile.Gesture.DOWN).toString(), "uppercut", "taking turns is usual for a punch");
        check(pad.does(Profile.Gesture.HOLD).lasts() && !pad.does(Profile.Gesture.LEFT).lasts() && !pad.does(Profile.Gesture.TAP).lasts(), "what lasts");
        check(Profile.Action.read("b 80 > aim").lasts() && !Profile.Action.read("b 80 > aim 300").lasts(), "what lasts at the end of a combo");
        check(Profile.Action.read("crouch").lasts() && !Profile.Action.read("crouch 600").lasts(), "what ends by itself");
        // New buttons get names of their own, and there is an end to them.
        Profile empty = new Profile("e", false);
        for (int i = 0; i < 100; i++) empty.add(Profile.Action.of(Doing.of("jab")));
        same(empty.pads.size(), Profile.MOST_PADS, "as many buttons as there may be");
        same(Profile.read("e", empty.text(), false).pads.size(), Profile.MOST_PADS, "and all are read again");
        check(!empty.pads.get(0).always, "a new button goes with the others");
        check(Profiles.builtIn("standard").copy("s", "S").add(Profile.Action.of(Doing.of("jab"))).always, "a new button is there at once where the others are hidden");
        Profile.Pad combo = Profile.read("c", "Pocket VR controls 1\nbutton c\ntap upper 100 > reload\nhold aim", false).pads.get(0);
        check(combo.label().equals("Reload") && combo.icon().equals(Doing.of("reload").face) && !combo.swiped(), "what a combo is called: " + combo.label());
        // The same button on either hand.
        check(Doing.of("upper").button(0) == PhoneRuntime.Y && Doing.of("upper").button(1) == PhoneRuntime.B && Doing.of("lower").button(0) == PhoneRuntime.X && Doing.of("lower").button(1) == PhoneRuntime.A, "upper and lower");
        check(Doing.of("a").button(0) == PhoneRuntime.A && !Doing.of("a").handed() && Doing.of("upper").handed(), "a button of one controller");
        check(Doing.lasts("lean") && Doing.lasts("crouch") && !Doing.lasts("punch") && Doing.of("throw").charges() && !Doing.of("grenade").charges(), "what goes on");
    }

    /** A recording is done again as it was, and leaves nothing on. */
    private static void tapes() {
        Tape tape = new Tape();
        // Both thumbs at 240 a second for as long as there is, and a button now and then.
        for (int at = 0; at < Tape.LONGEST; at += 4) {
            tape.add(at, 's', "", 0, (float) Math.sin(at / 300f), 0.5f);
            tape.add(at, 'l', "", 0.001f, 0);
            tape.add(at + 1, 'h', "", 1, 0.1f, at / 13000f);
            if (at % 1000 == 0) tape.add(at + 1, 'b', "", PhoneRuntime.A, at / 1000 % 2 == 0 ? 1 : 0);
        }
        String text = tape.toString();
        check(!tape.full() && text.length() < Profile.LONGEST_TAPE, "two thumbs for twelve seconds: " + text.length() + " characters");
        float[] turned = new float[1];
        List<String> presses = new ArrayList<>();
        Tape again = Tape.read(text);
        same(again.toString(), text, "a recording as text");
        while (again.play(1_000_000, (what, with, move) -> {
            if (what == 'l') turned[0] += with[0];
            if (what == 'b') presses.add(with[0] + "=" + with[1]);
        })) check(false, "it is over");
        check(Math.abs(turned[0] - 0.001f * Tape.LONGEST / 4) < 0.02f, "all of the turning: " + turned[0]);
        same(presses.size(), 12, "every press");
        // Nothing goes past a letting go: down, up, down stay three things.
        Tape quick = new Tape();
        quick.add(0, 'h', "", 0, 0.1f, 0);
        quick.add(3, 'r', "", 0);
        quick.add(6, 'h', "", 0, 0.5f, 0);
        same(quick.toString(), "0h0,0.1,0;3r0;6h0,0.5,0", "a quick finger");
        // What is on at the end is ended, the newest way of it.
        Tape.Held held = new Tape.Held();
        held.note('b', new float[] {PhoneRuntime.RIGHT_TRIGGER, 1}, "");
        held.note('b', new float[] {PhoneRuntime.A, 1}, "");
        held.note('b', new float[] {PhoneRuntime.A, 0}, "");
        held.note('s', new float[] {0, 0, 0.7f}, "");
        held.note('h', new float[] {1, 0, 0}, "");
        held.note('e', new float[] {0, 0, 0}, "");
        held.note('d', new float[] {0}, "");
        held.note('m', new float[] {1}, "throw");
        held.note('m', new float[] {1}, "punch");
        held.note('g', new float[] {0.3f, 0}, "");
        check(held.presses(PhoneRuntime.RIGHT_TRIGGER) && !held.presses(PhoneRuntime.A), "what is pressed");
        for (boolean cut : new boolean[] {false, true}) {
            StringBuilder ends = new StringBuilder();
            held.end(cut, (what, with, move) -> ends.append(what).append(move).append(with.length).append(' '));
            same(ends.toString(), cut ? "" : "b2 s3 r1 nthrow3 g2 ", "what ends it");
        }
        held.note('m', new float[] {1}, "throw");
        held.end(true, (what, with, move) -> check(what == 'c' && move.equals("throw") && with[0] == 1, "a throw that is cut short is not thrown"));
        check(Tape.read("0nthrow 1,0,0;5cthrow 1;9x1;q;12b1,1").toString().equals("0nthrow 1,0,0;5cthrow 1;12b1,1"), "what cannot be read is left out: " + Tape.read("0nthrow 1,0,0;5cthrow 1;9x1;q;12b1,1"));
        Tape much = new Tape();
        for (int i = 0; i < 5000; i++) much.add(i, 'b', "", 1, i % 2);
        check(much.full(), "too much for one");
    }

    /** What strangers send does no harm. */
    private static void strangers() {
        check(Profile.read("x", "", false) == null && Profile.read("x", "hello", false) == null && Profile.read("x", "\n\n", false) == null, "something else is no profile");
        check(Profile.read("x", "\n  Pocket VR controls 1\r\nname A\r\n", false).name.equals("A"), "a profile out of a message");
        StringBuilder much = new StringBuilder("Pocket VR controls 1\nname ").append("\uD83D\uDE80".repeat(500)).append("\nicon ").append("x".repeat(500)).append("\nabout ").append("y".repeat(5000));
        much.append("\nfocus 1e30\nput nothing left 1 1\nput a left\nscale a -5\ncrouch -3\ntape t ").append("9".repeat(100_000));
        for (int i = 0; i < 500; i++) much.append("\nbutton b").append(i).append("\ntap ").append("jab > ".repeat(500)).append("jab").append("\nsize 1e9\nat right NaN Infinity");
        much.append("\nbutton ../../etc\ntap rm\nbutton\ntap jab");
        Profile one = Profile.read("x", much.toString(), false);
        check(one.name.length() <= Profile.LONGEST && !Character.isHighSurrogate(one.name.charAt(one.name.length() - 1)), "a long name");
        check(one.face.length() <= 12 && one.about.length() <= 160, "a long icon");
        same(one.pads.size(), Profile.MOST_PADS, "too many buttons");
        for (Profile.Pad pad : one.pads) check(pad.does(Profile.Gesture.TAP).steps.size() <= Profile.MOST_STEPS && pad.size <= 90 && !Float.isNaN(pad.at.x) && Math.abs(pad.at.y) <= 2000, "a button without end");
        check(one.number(Profile.CROUCH) >= 0.25f && one.number(Profile.FOCUS) <= 50 && one.tapes.isEmpty() && one.moved.isEmpty() && one.sized.get("a") == 0.5f, "numbers within reason");
        same(Profile.id("../../Etc Passwd"), "etcpasswd", "a file name");
        check(Profile.read("x", "Pocket VR controls 1\nbutton a\ntap nothing_known\nbutton b\ntap jab > nothing_known\n", false).pads.size() == 1, "a button that does nothing is left out");
        for (int i = 0; i < 2000; i++) {  // and whatever else
            StringBuilder noise = new StringBuilder("Pocket VR controls 1\n");
            java.util.Random random = new java.util.Random(i);
            String[] words = {"button", "tap", "at", "free", "left", "size", "hide", "put", "scale", "tape", "key", "a", "jab", "@", ">", " ", "\n", "\n", "-1", "1e9", "\u2028", "\uD83D", "stick", "name"};
            for (int n = random.nextInt(60); n > 0; n--) noise.append(words[random.nextInt(words.length)]).append(random.nextBoolean() ? " " : "");
            Profile read = Profile.read("x", noise.toString(), false);
            same(Profile.read("x", read.text(), false).text(), read.text(), "noise " + i);
        }
    }

    /** No control lies on another, whatever the screen. */
    private static void layouts() {
        float[][] screens = {{640, 360, 1}, {740, 330, 2.6f}, {832, 384, 2.8125f}, {915, 412, 3.5f}, {960, 432, 2.5f}, {1280, 800, 1.5f}, {732, 412, 2.625f}, {780, 360, 3}};
        for (Profile one : Profiles.builtIn()) for (float[] screen : screens) for (float scale : new float[] {0.6f, 1, 1.5f}) {
            float w = screen[0] * screen[2], h = screen[1] * screen[2], unit = Layout.unit(w, h, screen[2], scale);
            Map<String, float[]> all = new HashMap<>();
            for (Layout.Own own : Layout.OWN) if (!one.hidden.contains(own.name)) all.put(own.name, circle(Layout.place(one, own), Layout.size(one, own), w, h, unit));
            for (Profile.Pad pad : one.pads) all.put("/" + pad.id, circle(pad.at, pad.size, w, h, unit));
            apart(all, one.id + " on " + screen[0] + "x" + screen[1] + " times " + scale);
            // The cross that takes a throw back is on the screen, and neither under the thumb nor where a drag begins to aim.
            for (Profile.Pad pad : one.pads) {
                boolean charges = false;
                for (Profile.Action action : pad.does.values()) for (Profile.Step step : action.steps) charges |= step.doing != null && step.doing.charges();
                if (!charges) continue;
                float[] at = all.get("/" + pad.id), cross = Layout.cross(at[0], at[1], new ArrayList<>(), w, h, unit);
                String where = one.id + "/" + pad.id + " on " + screen[0] + "x" + screen[1] + " times " + scale + ": the cross";
                check(cross[0] >= cross[2] && cross[1] >= cross[2] && cross[0] <= w - cross[2] && cross[1] <= h - cross[2], where + " is off the screen");
                check(Math.hypot(cross[0] - at[0], cross[1] - at[1]) >= 149 * unit, where + " is too near");
            }
        }
        // New buttons find room by themselves.
        for (Profile one : Profiles.builtIn()) {
            Profile more = one.copy("m", "M");
            for (int i = 0; i < 6; i++) more.add(Profile.Action.of(Doing.of("wave")));
            float w = 832 * 2.8125f, h = 384 * 2.8125f, unit = Layout.unit(w, h, 2.8125f, 1);
            Layout.settle(more, w, h, unit);
            Map<String, float[]> all = new HashMap<>();
            for (Layout.Own own : Layout.OWN) if (!more.hidden.contains(own.name)) all.put(own.name, circle(Layout.place(more, own), Layout.size(more, own), w, h, unit));
            for (Profile.Pad pad : more.pads) all.put("/" + pad.id, circle(pad.at, pad.size, w, h, unit));
            apart(all, one.id + " with six more");
            // The editor's own card is in the middle: 112 dp wide.
            for (Profile.Pad pad : more.pads) if (one.pad(pad.id) == null) {
                float[] at = all.get("/" + pad.id);
                check(Math.abs(at[0] - w / 2) > at[2] + 56 * unit || at[1] < 0.2f * h, one.id + ": a new button is under the editor's card");
            }
        }
    }
    private static float[] circle(Profile.Place at, float radius, float w, float h, float unit) {
        float[] middle = Layout.middle(at, radius * unit, w, h, unit);
        return new float[] {middle[0], middle[1], radius * unit, unit};
    }
    private static void apart(Map<String, float[]> all, String where) {
        List<String> names = new ArrayList<>(all.keySet());
        for (int i = 0; i < names.size(); i++) for (int j = i + 1; j < names.size(); j++) {
            float[] a = all.get(names.get(i)), b = all.get(names.get(j));
            double gap = (Math.hypot(a[0] - b[0], a[1] - b[1]) - a[2] - b[2]) / a[3];
            check(gap >= -0.01, where + ": " + names.get(i) + " and " + names.get(j) + " overlap by " + Math.round(-gap) + " dp");
        }
    }

    private static void store() throws IOException {
        File home = Files.createTempDirectory("controls").toFile();
        check(Profiles.own(home).isEmpty() && Profiles.choice(home, "a.b") == null, "nothing yet");
        same(Profiles.of(home, "com.vertigogames.pistol", "Pistol Game", false).id, "shooter", "the app chooses");
        same(Profiles.of(home, "a.b", "Pistol Game", true).id, "gorilla", "by what the game is made of");
        same(Profiles.of(home, "a.b", "Shooter", false).pad("reload").does(Profile.Gesture.TAP).toString(), "upper 100 > reload", "the magazine's button");
        Profile lower = Profiles.of(home, "com.xrealgames.zerocaliber2", "Zero Caliber 2", false);
        same(lower.pad("reload").does(Profile.Gesture.TAP) + "/" + lower.pad("reload").does(Profile.Gesture.LEFT), "lower 100 > reload/lower 100 > reload_vest", "where it is another");
        check(Profiles.of(home, "com.cloudheadgames.pistolwhip", "Pistol Whip", false).on(Profile.ONE) && !Profiles.of(home, "a.b", "Shooting Gallery", false).on(Profile.ONE), "one gun or two");
        Profile mine = Profiles.get(home, "shooter").copy(Profiles.unused(home, "My guns!"), Profiles.unusedName(home, "My guns!"));
        same(mine.id, "my-guns", "a file name of its own");
        Profiles.save(home, mine);
        same(Profiles.unused(home, "My guns"), "my-guns-2", "the next file name");
        same(Profiles.unusedName(home, "my GUNS!"), "my GUNS! 2", "the next name");
        same(Profiles.unusedName(home, "Shooter"), "Shooter 2", "not one of a built-in's");
        same(Profiles.unused(home, "Shooter"), "shooter-2", "nor its file name");
        same(Profiles.own(home).size(), 1, "one of the player's own");
        Profiles.choose(home, "a.b", "my-guns");
        Profiles.choose(home, "c.d", "gorilla");
        same(Profiles.of(home, "a.b", "Tennis", false).id, "my-guns", "what the player chose");
        same(Profiles.of(home, "a.b", "Tennis", true).id, "my-guns", "what the player chose for a game of gorillas");
        same(Profiles.gamesWith(home, "my-guns").toString(), "[a.b]", "who has it");
        Profiles.delete(home, "my-guns");
        same(Profiles.of(home, "a.b", "Tennis", false).id, "sport", "the app chooses again");
        same(Profiles.of(home, "c.d", "Tennis", false).id, "gorilla", "the other choice stays");
        Profiles.choose(home, "c.d", null);
        same(Profiles.of(home, "c.d", "Tennis", false).id, "sport", "no choice any more");
        // The longest names still get files of their own.
        for (int i = 0; i < 12; i++) {
            String id = Profiles.unused(home, "Shooting gallery for Space Pirate Trainer and more");
            check(!new File(home, "files/controls/" + id + ".txt").exists() && id.length() <= 40, "a file name twice: " + id);
            Profiles.save(home, mine.copy(id, "long"));
        }
        same(Profiles.own(home).size(), 12, "a dozen with long names");
        try {
            Profiles.save(home, Profiles.get(home, "gorilla"));
            check(false, "a built-in one was changed");
        } catch (IOException right) {
            checks++;
        }
        check(Profiles.get(home, "../../x") == null && Profiles.get(home, null) == null, "no such profile");
        for (File file : new File(home, "files/controls").listFiles()) file.delete();
    }

    /** Which files of an APK are its libraries: once the 32-bit ones were not found, and every such game was refused. */
    private static void libraries() throws IOException {
        String narrow = "lib/armeabi", wide = "lib/arm64-v8a/";
        same(Game.library("lib/armeabi-v7a/libgame.so", narrow), "libgame.so", "a 32-bit library");
        same(Game.library("lib/armeabi/libgame.so", narrow), "libgame.so", "one for the oldest processors");
        same(Game.library("lib/arm64-v8a/libgame.so", wide), "libgame.so", "a 64-bit one");
        for (String other : new String[] {"lib/armeabi-v7a/libgame.so", "lib/arm64-v8a/deeper/libgame.so", "lib/arm64-v8a/notes.txt", "assets/lib/arm64-v8a/libgame.so", "lib/arm64-v8a/"})
            check(Game.library(other, wide) == null, other + " is no 64-bit library");
        check(Game.library("lib/arm64-v8a/libgame.so", narrow) == null && Game.library("lib/armeabi-v7a/x/libgame.so", narrow) == null, "nor a 32-bit one");
        // A copy that somebody changed is told by what lies beside its own libraries.
        File home = Files.createTempDirectory("game").toFile();
        new File(home, "game.apk").createNewFile();
        Game.write(home, "a.b", "A", "a.b.C", null, new ArrayList<>(), new ArrayList<>(), new ArrayList<>(), new HashMap<>(), false, false, false, true, false, false);
        Game game = Game.read(home);
        check(game.arms && game.complete && !game.carriesFrida(), "a game without libraries");
        new File(home, "lib").mkdirs();
        String[][] all = {{"libunity.so"}, {"libother.config.so"}, {"libodd.config.so", "libodd.so"}, {"libfrida-gadget.so"}};
        for (int i = 0; i < all.length; i++) {
            for (String library : all[i]) new File(home, "lib/" + library).createNewFile();
            check(game.carriesFrida() == i > 1, "a changed copy: " + String.join(", ", all[i]));
            check(game.waitsForComputer() == i > 1, "it waits for a computer: " + String.join(", ", all[i]));
            check(game.headset() == 0, "a game sees the headset it is made for");
            game.setHeadset(3);
            check(Game.read(game.home).headset() == 3, "it sees the one the player chose");
            game.setHeadset(0);
            check(game.headset() == 0, "and its own again");
            for (String library : all[i]) new File(home, "lib/" + library).delete();
        }
        // Which one it is, told by a word on its own; there are others like it for other things.
        File gadget = new File(home, "lib/libodd.so"), settings = new File(home, "lib/libodd.config.so");
        Files.write(gadget.toPath(), "\0\00014.0.0\0x16.9.9\00016.7.19\0Frida/\00016.7.200\0ends here with nothing more".getBytes(StandardCharsets.ISO_8859_1));
        Files.write(settings.toPath(), "{\"interaction\": {\"type\": \"script\", \"path\": \"libmod.js.so\"}}".getBytes(StandardCharsets.UTF_8));
        same(game.frida(), "16.7.19", "the version of the Frida in it");
        check(!game.waitsForComputer(), "one with a script begins by itself");
        Files.write(settings.toPath(), "{\"interaction\": {\"type\": \"listen\", \"on_load\": \"wait\"}}".getBytes(StandardCharsets.UTF_8));
        check(game.waitsForComputer(), "one that listens waits");
        Files.write(settings.toPath(), "{\"interaction\": {\"type\": \"listen\", \"on_load\": \"resume\"}}".getBytes(StandardCharsets.UTF_8));
        check(!game.waitsForComputer(), "or not, if it says so");
        // A mod for a game from Meta's shop is one like any other. Only what the Frida is set up for tells the other kind.
        File shop = new File(home, "lib/libovrplatformloader.so");
        shop.createNewFile();
        check(!game.answersForShop(), "a mod for a game that has Meta's library");
        Files.write(settings.toPath(), "{\"interaction\": {\"type\": \"script\", \"path\": \"libs.so\", \"parameters\": {\"patch_ovrplatformloader\": \"1\"}}}".getBytes(StandardCharsets.UTF_8));
        check(game.answersForShop(), "one that answers for the shop");
        settings.delete();
        check(!game.answersForShop() && game.waitsForComputer() == game.carriesFrida(), "one without settings");
        gadget.delete();
        check(!game.answersForShop(), "Meta's library alone");
        shop.delete();
        same(game.frida(), "", "none");
    }

    /** Whose a data file is, by its place in an archive or a folder. */
    private static void files() throws IOException {
        File home = Files.createTempDirectory("game").toFile();
        new File(home, "game.apk").createNewFile();
        Game.write(home, "com.a.b", "A", "a.b.C", null, new ArrayList<>(), new ArrayList<>(), new ArrayList<>(), new HashMap<>(), false, false, false, false, false, false);
        Game game = Game.read(home);
        same(game.ready(), "A is ready.", "one file");
        check(game.isFlat(), "without a library there is no VR");
        for (String data : new String[] {"G/com.a.b/main.1.com.a.b.obb", "main.1.com.a.b.obb", "Android/obb/com.a.b/levels.bundle", "Android/data/com.a.b/files/saves/one.sav"})
            check(Extra.of(data) != null, data + " says whose it is");
        for (String other : new String[] {"G/com.a.b/levels.bundle", "readme.txt", "Android/data/com.a.b/files/../../x", "Android/data/com.a.b/cache/x", "Android/obb/com.a.b/../x"})
            check(Extra.of(other) == null, other + " does not");
        check(Extra.isNamed("G/com.a.b/levels.bundle") && Extra.within("G/com.a.b/levels.bundle", game) != null, "in a folder called like the game");
        check(Extra.within("G/com.a.bc/levels.bundle", game) == null && !Extra.isNamed("G/levels/x.bundle"), "in another");
        check(Extra.isData("Android/data/com.a.b/files/a.apk") && !Extra.isData("G/a.apk"), "a game's own file with a game's ending");
        // The outermost folder says whose it is, whatever the game keeps in it.
        Extra level = Extra.of("Android/obb/com.a.b/data/maps/files/m1.bin"), mod = Extra.of("Android/data/com.a.b/files/mods/data/x/files/y.bin");
        check(!level.isOwn() && level.game.equals("com.a.b") && level.name.equals("data/maps/files/m1.bin"), "a level in a folder called data: " + level.game + " " + level.name);
        check(mod.isOwn() && mod.game.equals("com.a.b") && mod.name.equals("mods/data/x/files/y.bin"), "a mod in one: " + mod.game + " " + mod.name);
        check(!Extra.of("data/maps/files/m1.bin").isFor(game, home) && mod.isFor(game, home), "in a game's own archive another name says nothing");
        check(Extra.picked("/storage/emulated/0/Android/data/org.messenger/files/game.apk") == null, "a game that lies in another app's folder");
        same(Extra.within("\u0130ndirilenler/com.a.b/levels.bundle", game).name, "levels.bundle", "below a word that grows in small letters");
        same(Extra.within("com.a.b/com.a.b/levels.bundle", game).name, "levels.bundle", "in the last folder with the game's name");
        // Services with a process of their own have places of their own.
        File other = Files.createTempDirectory("game").toFile();
        new File(other, "game.apk").createNewFile();
        Game.write(other, "com.a.b", "A", "a.b.C", null, new ArrayList<>(), java.util.Arrays.asList("a.One", "a.Apart"), java.util.Arrays.asList("a.Apart"), new HashMap<>(), false, false, false, false, false, false);
        Game two = Game.read(other);
        same(Parts.placeOfService(two, "a.One") + " " + Parts.placeOfService(two, "a.Apart"), "com.flatplay.lab.GameService0 com.flatplay.lab.GameHelper0", "their places");
        same(Parts.serviceAt(two, "com.flatplay.lab.GameService0") + " " + Parts.serviceAt(two, "com.flatplay.lab.GameHelper0"), "a.One a.Apart", "and back");
    }

    /** What Android cannot read is told as what it is. */
    private static void archives() throws IOException {
        File file = Files.createTempFile("archive", ".zip").toFile();
        byte[] plain = zip("G/game.apk", "G/readme.txt");
        same(told(file, plain), "null", "a good one");
        byte[] windows = plain.clone(), locked = plain.clone();
        for (int at = 0; at + 4 < plain.length; at++) if (plain[at] == 'P' && plain[at + 1] == 'K' && plain[at + 2] == 1 && plain[at + 3] == 2) {
            windows[at + 10] = 9;
            locked[at + 8] |= 1;
        }
        check(told(file, windows).contains("packed in a way"), "Deflate64: " + told(file, windows));
        check(told(file, locked).contains("password"), "a password: " + told(file, locked));
        check(told(file, zip("base/dex/classes.dex", "base/manifest/AndroidManifest.xml")).contains(".aab"), "a bundle for a store");
        same(told(file, new byte[100]), "null", "nothing");
        same(told(file, java.util.Arrays.copyOf(plain, plain.length - 30)), "null", "one that was cut off");
        check(Archives.strange(new byte[] {'7', 'z', (byte) 0xbc, (byte) 0xaf, 0x27, 0x1c}).contains("7z") && Archives.strange("Rar!..".getBytes()).contains("RAR"), "other kinds");
        check(Archives.strange(java.util.Arrays.copyOf(plain, 6)) == null && Archives.strange(new byte[6]) == null, "no other kind");
    }
    private static String told(File file, byte[] all) throws IOException {
        Files.write(file.toPath(), all);
        return String.valueOf(Archives.why(file));
    }
    private static byte[] zip(String... names) throws IOException {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        try (java.util.zip.ZipOutputStream zip = new java.util.zip.ZipOutputStream(out)) {
            for (String name : names) {
                zip.putNextEntry(new java.util.zip.ZipEntry(name));
                zip.write(name.getBytes());
            }
        }
        return out.toByteArray();
    }

    /** Whether a Unity game's code names places in the phone's storage that all apps share. */
    private static void shared() throws IOException {
        String far = "x".repeat((1 << 16) - 5);
        for (String yes : new String[] {"/sdcard/Music/", "/sdcard", "a/storage/emulated/0/Download", "/storage/emulated/legacy", far + "/storage/emulated/0/x", "/sdcard/Android/data/x/sdcard/y"})
            for (java.nio.charset.Charset as : new java.nio.charset.Charset[] {java.nio.charset.StandardCharsets.US_ASCII, java.nio.charset.StandardCharsets.UTF_16LE})
                check(Importer.namesShared(new java.io.ByteArrayInputStream(yes.getBytes(as))), "shared: " + yes.replace(far, "...") + " in " + as);
        for (String no : new String[] {"", "/sdcard/Android/data/", "/storage/emulated/0/Android/obb", "sdcard/x", far + "/storage/emulated/0/Android/data", "/storage/self/primary"})
            check(!Importer.namesShared(new java.io.ByteArrayInputStream(no.getBytes(java.nio.charset.StandardCharsets.UTF_16LE))), "not shared: " + no.replace(far, "..."));
    }

    private static void guesses() {
        String[][] games = {
            {"com.fyian.TheThrillOfTheFight", "The Thrill Of The Fight", "boxing"}, {"com.beatgames.beatsaber", "Beat Saber", "rhythm"},
            {"com.AnotherAxiom.GorillaTag", "Gorilla Tag", "gorilla"}, {"com.x.gorillataghorror", "Tag Horror", "gorilla"}, {"unity.SUPERHOT_Team.SUPERHOT_VR_QA", "SUPERHOT VR", "shooter"},
            {"com.davevillz.pavlov", "Pavlov Shack", "shooter"}, {"com.cloudheadgames.pistolwhip", "Pistol Whip", "gallery"}, {"com.drbeef.quakequest", "QuakeQuest", "shooter"},
            {"com.drbeef.lambda1vr", "Lambda1VR", "shooter"}, {"com.survios.Creed", "Creed: Rise to Glory", "boxing"}, {"com.warpfrog.BladeAndSorcery", "Blade & Sorcery: Nomad", "swords"},
            {"com.crytek.theclimb2", "The Climb 2", "climbing"}, {"com.MightyCoconut.WalkaboutMiniGolf", "Walkabout Mini Golf", "sport"}, {"com.forfun.eleven", "Eleven Table Tennis", "sport"},
            {"com.sealost.indeath", "In Death: Unchained", "bow"}, {"com.AgainstGravity.RecRoom", "Rec Room", "social"}, {"com.vrchat.oculus.quest", "VRChat", "social"},
            {"com.owlchemylabs.jobsimulator", "Job Simulator", "adventure"}, {"com.x.gunfight", "Gunfight", "shooter"}, {"com.ubi.rayman", "Rayman", "standard"}, {"a.b", "\u9B54\u6CD5", "standard"},
            {"com.x.streetracer", "Street Racer", "driving"}, {"com.StressLevelZero.BONELAB", "BONELAB", "shooter"}, {"com.x.y", "Fight Night", "boxing"}, {"com.x.y", "Robot Warfare", "shooter"},
            {"com.x.y", "Fire Fighter VR", "standard"}, {"com.x.y", "Puzzle Box VR", "adventure"}, {"com.x.y", "Mountain Bike VR", "standard"}, {"com.x.y", "Escape from Monkey Island", "adventure"},
            {"com.oculus.LocalMusicPlayerVR", "Local Music Player", "standard"}, {"com.drbeef.rtcwquest", "RTCWQuest", "shooter"}, {"com.x.y", "Big Laser Tag", "shooter"}, {"com.x.y", "Monke Runners", "gorilla"},
            {"com.x.y", "Capuchin", "gorilla"}, {"com.x.y", "Scary Tag", "gorilla"},
            {"com.arcanemiracle.warofwizards", "War of Wizards", "magic"}, {"com.x.y", "Assassin's Creed Nexus VR", "swords"}, {"com.halfbrick.fruitninjavr", "Fruit Ninja", "rhythm"},
            {"com.FiveMindCreations.PowerBeatsVR", "PowerBeatsVR", "boxing"}, {"com.x.y", "Samba de Amigo: Virtual Party", "rhythm"}, {"com.GameFormatic.CMSVRQuest", "Car Mechanic Simulator", "adventure"},
            {"com.codemasters.gridlegends", "GRID Legends", "driving"}, {"com.x.y", "QuiVr", "bow"}, {"com.forevr.corn_hole", "ForeVR Cornhole", "sport"}, {"com.x.y", "Vader Immortal", "swords"},
            {"com.CMGames.IntoTheRadius2", "Into the Radius 2", "shooter"}, {"com.polyarc.MossGame", "Moss", "standard"}, {"com.Drool.Thumper.quest", "Thumper", "standard"},
        };
        for (String[] game : games) same(Profiles.guess(game[0], game[1], false), game[2], game[1]);
        same(Profiles.guess("com.x.y", "Zombie Shooter", true), "gorilla", "its code says more than its name");
        for (Profile one : Profiles.builtIn()) check(!one.id.isEmpty(), "ids");
        same(Profiles.words("com.fyian.TheThrillOfTheFight2"), " com fyian the thrill of the fight 2 ", "words");
    }
}
