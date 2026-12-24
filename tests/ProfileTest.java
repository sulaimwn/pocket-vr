// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The controls' profiles without a phone: ProfileTest.java moves.cpp. Compiled with the app's classes, run by any JVM.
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
        layouts();
        store();
        guesses();
        System.out.println(checks + " checks, " + wrong + " wrong");
        if (wrong > 0) System.exit(1);
    }

    /** What the buttons are said to do is what the native half can do. */
    private static void moves(String source) {
        Map<String, String> known = new HashMap<>();
        Matcher found = Pattern.compile("\\{\\.name = \"(\\w+)\"([^\\n]*?)\\}(?=[, ]|$)", Pattern.MULTILINE).matcher(source);
        while (found.find()) known.put(found.group(1), found.group(2));
        check(known.size() > 60, "moves.cpp has only " + known.size() + " moves");
        List<String> asked = new ArrayList<>();
        String held = " throw slash block bow wheel flight crouch lie look_back ";  // those with code of their own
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
        // New buttons get names of their own, and there is an end to them.
        Profile empty = new Profile("e", false);
        for (int i = 0; i < 100; i++) empty.add(Profile.Action.of(Doing.of("jab")));
        same(empty.pads.size(), Profile.MOST_PADS, "as many buttons as there may be");
        same(Profile.read("e", empty.text(), false).pads.size(), Profile.MOST_PADS, "and all are read again");
    }

    /** What strangers send does no harm. */
    private static void strangers() {
        check(Profile.read("x", "", false) == null && Profile.read("x", "hello", false) == null && Profile.read("x", "\n\n", false) == null, "something else is no profile");
        check(Profile.read("x", "\n  Pocket VR controls 1\r\nname A\r\n", false).name.equals("A"), "a profile out of a message");
        StringBuilder much = new StringBuilder("Pocket VR controls 1\nname ").append("\uD83D\uDE80".repeat(500)).append("\nicon ").append("x".repeat(500)).append("\nabout ").append("y".repeat(5000));
        for (int i = 0; i < 500; i++) much.append("\nbutton b").append(i).append("\ntap ").append("jab > ".repeat(500)).append("jab").append("\nsize 1e9\nat right NaN Infinity");
        much.append("\nbutton ../../etc\ntap rm\nbutton\ntap jab\nfocus 1e30\nput nothing left 1 1\nput a left\nscale a -5\ncrouch -3\ntape t ").append("9".repeat(100_000));
        Profile one = Profile.read("x", much.toString(), false);
        check(one.name.length() <= Profile.LONGEST && !Character.isHighSurrogate(one.name.charAt(one.name.length() - 1)), "a long name");
        check(one.face.length() <= 12 && one.about.length() <= 160, "a long icon");
        same(one.pads.size(), Profile.MOST_PADS, "too many buttons");
        for (Profile.Pad pad : one.pads) check(pad.does(Profile.Gesture.TAP).steps.size() <= Profile.MOST_STEPS && pad.size <= 90 && !Float.isNaN(pad.at.x) && Math.abs(pad.at.y) <= 2000, "a button without end");
        check(one.number(Profile.CROUCH) >= 0.25f && one.number(Profile.FOCUS) <= 50 && one.tapes.isEmpty() && one.moved.isEmpty(), "numbers within reason");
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
        same(Profiles.of(home, "com.vertigogames.pistol", "Pistol Game").id, "shooter", "the app chooses");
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
        same(Profiles.of(home, "a.b", "Tennis").id, "my-guns", "what the player chose");
        same(Profiles.gamesWith(home, "my-guns").toString(), "[a.b]", "who has it");
        Profiles.delete(home, "my-guns");
        same(Profiles.of(home, "a.b", "Tennis").id, "sport", "the app chooses again");
        same(Profiles.of(home, "c.d", "Tennis").id, "gorilla", "the other choice stays");
        Profiles.choose(home, "c.d", null);
        same(Profiles.of(home, "c.d", "Tennis").id, "sport", "no choice any more");
        try {
            Profiles.save(home, Profiles.get(home, "gorilla"));
            check(false, "a built-in one was changed");
        } catch (IOException right) {
            checks++;
        }
        check(Profiles.get(home, "../../x") == null && Profiles.get(home, null) == null, "no such profile");
        for (File file : new File(home, "files/controls").listFiles()) file.delete();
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
            {"com.arcanemiracle.warofwizards", "War of Wizards", "magic"}, {"com.x.y", "Assassin's Creed Nexus VR", "swords"}, {"com.halfbrick.fruitninjavr", "Fruit Ninja", "rhythm"},
            {"com.FiveMindCreations.PowerBeatsVR", "PowerBeatsVR", "boxing"}, {"com.x.y", "Samba de Amigo: Virtual Party", "rhythm"}, {"com.GameFormatic.CMSVRQuest", "Car Mechanic Simulator", "adventure"},
            {"com.codemasters.gridlegends", "GRID Legends", "driving"}, {"com.x.y", "QuiVr", "bow"}, {"com.forevr.corn_hole", "ForeVR Cornhole", "sport"}, {"com.x.y", "Vader Immortal", "swords"},
            {"com.CMGames.IntoTheRadius2", "Into the Radius 2", "shooter"}, {"com.polyarc.MossGame", "Moss", "standard"}, {"com.Drool.Thumper.quest", "Thumper", "standard"},
        };
        for (String[] game : games) same(Profiles.guess(game[0], game[1]), game[2], game[1]);
        for (Profile one : Profiles.builtIn()) check(!one.id.isEmpty(), "ids");
        same(Profiles.words("com.fyian.TheThrillOfTheFight2"), " com fyian the thrill of the fight 2 ", "words");
    }
}
