// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;

/**
 * Everything a button of the player's can do. Profiles name these (Profile), the
 * editor lists them (PadEditor) and PhoneControls does them. Uses only java.*, so
 * that it can be tested without a phone.
 */
final class Doing {
    enum Kind {
        MOVE,     // a movement of moves.cpp
        PRESS,    // a button of the controllers
        RAPID,    // the same, again and again
        REACH,    // the arm stretches until the hand touches something, holds on there and is pulled by the finger
        POKE,     // a finger presses what is in the middle of the view
        WRIST,    // the hand turns with the phone or the finger
        CENTER,   // the view looks ahead again
        TURN,     // the view turns by a step
        WAIT      // nothing, for a while: only between others
    }
    enum How {
        ONCE,     // done at the press
        HELD,     // lasts as long as the button is held
        AGAIN     // goes on and on while it is held
    }

    static final String BODY = "Body", GUNS = "Guns", POCKETS = "Pockets", FISTS = "Fists", BLADES = "Blades", THROWS = "Throw & bow", SPORT = "Sport", MAGIC = "Magic",
            ARMS = "Move by the arms", THINGS = "Use things", OTHERS = "Gestures", BUTTONS = "Controller buttons";
    static final String[] GROUPS = {BODY, GUNS, POCKETS, FISTS, BLADES, THROWS, SPORT, MAGIC, ARMS, THINGS, OTHERS, BUTTONS};

    final String id, name, face, group, about;
    final Kind kind;
    final How how;
    final String move;    // its name in moves.cpp
    final int side;       // 0 left, 1 right; -1: the hand that the player chose for it
    private final int button;  // PhoneRuntime's number
    private int left;     // and that of the same button on the left controller, if it goes by the hand
    boolean stays;        // a tap keeps it on until the next, unless the player wants it otherwise
    boolean own;          // it is for that hand whether or not the hand holds something
    boolean free;         // an empty hand does it, if there is one
    boolean turns;        // left and right take turns, unless the player wants it otherwise

    private Doing(String id, String name, String face, String group, Kind kind, How how, String move, int side, int button, String about) {
        this.id = id;
        this.name = name;
        this.face = face;
        this.group = group;
        this.kind = kind;
        this.how = how;
        this.move = move;
        this.side = side;
        this.button = left = button;
        this.about = about;
    }

    /** Whether it matters which hand does it. */
    boolean handed() {
        return side < 0 && (kind == Kind.MOVE && !group.equals(BODY) && !BOTH.contains(" " + id + " ") || kind == Kind.REACH || kind == Kind.WRIST || kind == Kind.PRESS && button != left);
    }
    /** Whether it is drawn back, stronger the longer, until the button is let go. */
    boolean charges() { return how == How.HELD && (group.equals(THROWS) || group.equals(SPORT) || group.equals(MAGIC) || id.equals("chop")); }
    /** The controllers' button it presses with this hand. */
    int button(int hand) { return hand == 0 ? left : button; }
    // Both hands do the same in these.
    private static final String BOTH = " block wheel leap launch spring pull_up brake haul pinch corner swim clap shrug cheer dance t_pose ";

    private static final Map<String, Doing> ALL = new LinkedHashMap<>();
    static Iterable<Doing> all() { return ALL.values(); }
    /** Null for one this version does not know. */
    static Doing of(String id) { return ALL.get(id); }

    private static Doing add(Doing one) {
        ALL.put(one.id, one);
        if (one.kind == Kind.MOVE && one.how != How.ONCE) LASTING.add(one.move);
        return one;
    }
    // Movements that go on until they are ended.
    private static final Set<String> LASTING = new HashSet<>();
    static boolean lasts(String move) { return LASTING.contains(move); }
    private static Doing once(String group, String id, String name, String face, String about) { return add(new Doing(id, name, face, group, Kind.MOVE, How.ONCE, id, -1, -1, about)); }
    private static Doing held(String group, String id, String name, String face, String about) { return add(new Doing(id, name, face, group, Kind.MOVE, How.HELD, id, -1, -1, about)); }
    private static Doing again(String group, String id, String name, String face, String about) { return add(new Doing(id, name, face, group, Kind.MOVE, How.AGAIN, id, -1, -1, about)); }
    private static Doing press(String id, String name, String face, int button, String about) { return add(new Doing(id, name, face, BUTTONS, Kind.PRESS, How.HELD, null, -1, button, about)); }

    static {
        held(BODY, "crouch", "Crouch", "\uD83E\uDDCE", "You go down on your knees. Tap to stay down, or hold.").stays = true;
        held(BODY, "lie", "Lie down", "\u23EC", "Flat on the floor. Tap to stay down, or hold.").stays = true;
        add(new Doing("lean_left", "Lean", "\uD83D\uDC48", BODY, Kind.MOVE, How.HELD, "lean", 0, -1, "Your head goes to the left: look round a corner, dodge a wall or a punch."));
        add(new Doing("lean_right", "Lean", "\uD83D\uDC49", BODY, Kind.MOVE, How.HELD, "lean", 1, -1, "Your head goes to the right: look round a corner, dodge a wall or a punch."));
        held(BODY, "duck", "Duck", "\uD83E\uDD86", "Quickly down and up again. Hold it to stay under something.");
        once(BODY, "weave", "Weave", "\u3030\uFE0F", "Under a punch and up on the other side.");
        once(BODY, "jump", "Jump", "\uD83E\uDD98", "A real hop, for games that watch your head. Many others jump with a button instead.");
        once(BODY, "about_face", "Turn round", "\uD83D\uDD04", "Half a turn, at once.");
        held(BODY, "look_back", "Look back", "\uD83D\uDD19", "Look behind you while you hold it.");
        add(new Doing("turn_left", "Turn", "\u2B05\uFE0F", BODY, Kind.TURN, How.ONCE, null, 0, -1, "A quick step to the left."));
        add(new Doing("turn_right", "Turn", "\u27A1\uFE0F", BODY, Kind.TURN, How.ONCE, null, 1, -1, "A quick step to the right."));
        once(BODY, "nod", "Nod", "\uD83D\uDE42", "Yes.");
        once(BODY, "shake_head", "No", "\uD83D\uDE45", "Shake your head.");
        add(new Doing("center", "Center", "\uD83E\uDDED", BODY, Kind.CENTER, How.ONCE, null, -1, -1, "Look straight ahead again."));

        held(GUNS, "aim", "Aim", "\uD83C\uDFAF", "Brings the gun up to your eye. Drag to aim slowly, tap the screen to shoot.");
        held(GUNS, "two_hands", "Two hands", "\uD83E\uDD32", "The other hand takes the front of the gun. Tap to keep it there.").stays = true;
        once(GUNS, "reload", "Reload", "\uD83D\uDD0B", "The other hand takes a magazine at your other hip and pushes it into the gun. Then Rack, if it was empty.");
        once(GUNS, "reload_vest", "Reload (vest)", "\uD83E\uDDBA", "The same, with the magazines on your belly: Arizona Sunshine 2, Contractors.");
        once(GUNS, "gun_belt", "Gun to belt", "\uD83E\uDD4B", "Holds the gun itself to your belt, where some games fill it.");
        once(GUNS, "rack", "Rack", "\uD83D\uDD27", "The other hand pulls the slide or bolt back once.");
        once(GUNS, "bolt", "Bolt", "\uD83D\uDD29", "Pulls the handle at the side of a rifle.");
        once(GUNS, "pump", "Pump", "\u2195\uFE0F", "The other hand pumps a shotgun.");
        once(GUNS, "tip_down", "Tip down", "\u2935\uFE0F", "Points the gun at the floor for a moment: reloads in Pistol Whip.");
        held(GUNS, "grenade", "Grenade", "\uD83E\uDDE8", "The free hand takes one from your chest, the pin is pulled, and it flies when you let go.").free = true;
        again(GUNS, "shake_off", "Shake off", "\uD83E\uDDDF", "Both hands up and down: out of a grip.");
        add(new Doing("rapid_rt", "Rapid", "\uD83D\uDCA5", GUNS, Kind.RAPID, How.AGAIN, null, 1, PhoneRuntime.RIGHT_TRIGGER, "Pulls the right trigger again and again while you hold it."));
        add(new Doing("rapid_lt", "Rapid", "\uD83D\uDCA5", GUNS, Kind.RAPID, How.AGAIN, null, 0, PhoneRuntime.LEFT_TRIGGER, "Pulls the left trigger again and again while you hold it."));

        pocket("hip", "Hip", "\uD83D\uDC56", "Takes what hangs at the hand's own hip, or puts back what it holds.");
        pocket("other_hip", "Other hip", "\uD83D\uDC56", "Reaches across to the other hip.");
        pocket("belt", "Belt", "\uD83E\uDD4B", "The front of your belt: magazines, tools.");
        pocket("chest", "Chest", "\uD83E\uDDBA", "Your chest: grenades, a knife, a radio.");
        pocket("shoulder", "Shoulder", "\uD83C\uDF92", "Over the hand's own shoulder: a rifle, a backpack.");
        pocket("other_shoulder", "Far shoulder", "\uD83C\uDF92", "Over the other shoulder.");
        pocket("back", "Lower back", "\uD83E\uDDF3", "Behind you, at the belt.");
        pocket("floor", "Floor", "\uD83D\uDC47", "Bends down and picks up what you look at, or puts it there.");

        once(FISTS, "punch", "Punch", "\uD83E\uDD1C", "Straight out where you look. With something in the hand it stabs.").turns = true;
        once(FISTS, "jab", "Jab", "\uD83E\uDD4A", "A short, quick punch.").turns = true;
        once(FISTS, "hook", "Hook", "\uD83E\uDD1B", "Round from the side.").turns = true;
        once(FISTS, "uppercut", "Uppercut", "\uD83C\uDD99", "Up from below, under the chin.").turns = true;
        once(FISTS, "body_blow", "Body blow", "\uD83E\uDEC1", "Low, from beside your hip, to the body.").turns = true;
        again(FISTS, "flurry", "Flurry", "\uD83C\uDF2A\uFE0F", "One punch after the other while you hold it.");
        held(FISTS, "block", "Block", "\uD83D\uDE46", "Both hands before your face.");

        held(BLADES, "slash", "Slash", "\u2694\uFE0F", "Swings where you swipe. A tap swings to and fro.");
        once(BLADES, "stab", "Stab", "\uD83D\uDDE1\uFE0F", "Drawn back, then straight ahead.");
        held(BLADES, "chop", "Chop", "\uD83E\uDE93", "From high over your head straight down. Hold it to keep it raised.");
        once(BLADES, "spin", "Spin", "\uD83C\uDF00", "Once round with your arm out: hits everything near you.");
        held(BLADES, "fend", "Parry", "\uD83E\uDD62", "Holds the blade level before your face.");
        held(BLADES, "shield", "Shield", "\uD83D\uDEE1\uFE0F", "One hand before your chest.");

        held(THROWS, "throw", "Throw", "\uD83E\uDD3E", "Hold for more, let go to throw where you look.");
        held(THROWS, "toss", "Toss", "\uD83D\uDCA3", "A gentle lob, just ahead.");
        held(THROWS, "underarm", "Underarm", "\uD83C\uDFB3", "Low swing from behind, for bowling and grenades. Hold for more.");
        held(THROWS, "dart", "Dart", "\uD83D\uDCCC", "A short, straight throw from beside your eye.");
        held(THROWS, "disc", "Disc", "\uD83E\uDD4F", "From across your body, spinning. Hold for more.");
        held(THROWS, "bow", "Bow", "\uD83C\uDFF9", "Hold to draw, drag to aim, let go to shoot.");

        held(SPORT, "forehand", "Forehand", "\uD83C\uDFBE", "A stroke from the racket's side. Hold for more.");
        held(SPORT, "backhand", "Backhand", "\uD83C\uDFD3", "A stroke from across your body. Hold for more.");
        held(SPORT, "smash", "Smash", "\uD83C\uDFF8", "From high above, down.");
        once(SPORT, "serve", "Serve", "\uD83E\uDD4E", "The other hand throws the ball up, the racket hits it.");
        held(SPORT, "putt", "Putt", "\u26F3", "A low push along the floor. Hold for more.");
        held(SPORT, "golf", "Golf swing", "\uD83C\uDFCC\uFE0F", "A full swing across. Hold for more.");
        held(SPORT, "bat", "Bat", "\uD83C\uDFCF", "Swings a bat across.");
        held(SPORT, "basket", "Shoot hoops", "\uD83C\uDFC0", "Up over your head and off. Hold for more.");
        held(SPORT, "cast", "Cast", "\uD83C\uDFA3", "Throws a fishing line out.");
        again(SPORT, "reel", "Reel in", "\uD83E\uDDF5", "Winds the line in, by the trigger and by a crank.");
        once(SPORT, "rod_up", "Strike", "\uD83D\uDC1F", "A quick lift of the rod: hooks the fish.");

        held(MAGIC, "fireball", "Fireball", "\uD83D\uDD25", "Turns your palm up and charges, throws when you let go.");
        once(MAGIC, "force_push", "Force push", "\uD83D\uDCA8", "Pulls the flat hand in and thrusts it out.").free = true;
        held(MAGIC, "blast", "Blast", "\u26A1", "Both hands together, charged, then out.");
        again(MAGIC, "circles", "Circles", "\u2B55", "Both hands draw circles.");
        held(MAGIC, "to_me", "Pull to me", "\uD83E\uDDF2", "Points, closes and draws back: things far off fly into your hand.").free = true;

        once(ARMS, "leap", "Leap", "\uD83D\uDC38", "Both hands push you off the ground, ahead. Look up to leap higher.");
        held(ARMS, "launch", "Launch", "\uD83D\uDE80", "The same with a run-up of the arms: hold it to aim, let go to fly.");
        once(ARMS, "spring", "Jump up", "\uD83E\uDD98", "Both hands push you straight up.");
        add(new Doing("wall_left", "Kick off", "\uD83E\uDDF1", ARMS, Kind.MOVE, How.ONCE, "wall", 0, -1, "Pushes you off a wall on your left."));
        add(new Doing("wall_right", "Kick off", "\uD83E\uDDF1", ARMS, Kind.MOVE, How.ONCE, "wall", 1, -1, "Pushes you off a wall on your right."));
        again(ARMS, "pinch", "Climb a tree", "\uD83C\uDF34", "Both hands squeeze a trunk or a pole before you and pull you up it, again and again.");
        again(ARMS, "corner", "Climb a gap", "\uD83E\uDE9F", "Both hands press outwards, between two walls or in a corner, and push you up.");
        once(ARMS, "haul", "Up the ledge", "\uD83E\uDDB8", "Both hands over an edge above you, and down with it: you are on top.");
        held(ARMS, "hang", "Hang", "\uD83D\uDC12", "One hand over a branch: you hang on it. Let go to swing on ahead.");
        again(ARMS, "swim", "Swim", "\uD83C\uDFCA", "Strokes with both arms.");
        again(ARMS, "climb", "Climb", "\uD83E\uDDD7", "Hand over hand, with the grips, up what is before you.");
        once(ARMS, "pull_up", "Pull up", "\uD83D\uDCAA", "Both hands grip above you and pull you over the edge.");
        held(ARMS, "brake", "Stop", "\uD83D\uDED1", "Both hands down on the ground: you stand still.");
        once(ARMS, "tag", "Tag", "\uD83C\uDFC3", "A long, quick reach at who is ahead.");

        add(new Doing("reach", "Reach", "\uD83D\uDD90\uFE0F", THINGS, Kind.REACH, How.HELD, null, -1, -1, "The free hand goes out until it touches something and holds on. Drag to pull: doors, levers, drawers, ledges.")).free = true;
        add(new Doing("poke", "Poke", "\uD83D\uDC46", THINGS, Kind.POKE, How.ONCE, null, -1, -1, "Presses what is in the middle of the view with a finger."));
        add(new Doing("wrist", "Wrist", "\uD83E\uDD1A", THINGS, Kind.WRIST, How.HELD, null, -1, -1, "The hand turns as you tilt the phone, or drag."));
        again(THINGS, "mouth", "Eat", "\uD83C\uDF54", "Brings what the hand holds to your mouth, bite by bite.");
        held(THINGS, "drink", "Drink", "\uD83E\uDD64", "To your lips, and tips it.");
        once(THINGS, "head", "On the head", "\uD83C\uDFA9", "Puts it on your head, or takes it off.");
        held(THINGS, "ear", "To the ear", "\uD83D\uDCDE", "Phones and radios.");
        held(THINGS, "watch", "Look at wrist", "\u231A", "Turns your wrist up to you, for menus worn there. Tap to keep it up.").stays = true;
        once(THINGS, "turn_key", "Turn a key", "\uD83D\uDD11", "Takes hold ahead of you and turns.").free = true;
        again(THINGS, "crank", "Crank", "\uD83C\uDFA1", "Takes hold ahead of you and goes round and round: valves, winches.").free = true;
        once(THINGS, "lever", "Lever", "\uD83D\uDD79\uFE0F", "Takes hold ahead of you and pulls down.").free = true;
        once(THINGS, "push", "Push", "\uD83D\uDEAA", "A flat hand straight ahead: doors, big buttons.").free = true;
        held(THINGS, "wheel", "Wheel", "\uD83D\uDE97", "Both hands on a steering wheel. Steer with the left stick, or by dragging. Tap to keep hold of it.").stays = true;
        held(THINGS, "flight", "Flight stick", "\u2708\uFE0F", "One hand on a plane's stick. Steer with the left stick, or by dragging. Tap to keep hold of it.").stays = true;

        again(OTHERS, "wave", "Wave", "\uD83D\uDC4B", "Hello!").free = true;
        held(OTHERS, "thumb", "Thumbs up", "\uD83D\uDC4D", "Good!").free = true;
        held(OTHERS, "point", "Point", "\u261D\uFE0F", "At what you look at.").free = true;
        again(OTHERS, "clap", "Clap", "\uD83D\uDC4F", "Applause.");
        held(OTHERS, "high_five", "High five", "\u270B", "A flat hand up and out.").free = true;
        held(OTHERS, "fist_bump", "Fist bump", "\uD83D\uDC4A", "A fist out to theirs.").free = true;
        again(OTHERS, "shake_hands", "Shake hands", "\uD83E\uDD1D", "Nice to meet you.").free = true;
        held(OTHERS, "salute", "Salute", "\uD83C\uDF96\uFE0F", "Hand to the forehead.").free = true;
        held(OTHERS, "shrug", "Shrug", "\uD83E\uDD37", "Who knows.");
        again(OTHERS, "cheer", "Cheer", "\uD83D\uDE4C", "Both fists up.");
        again(OTHERS, "dance", "Dance", "\uD83D\uDD7A", "Until you tap again.").stays = true;
        held(OTHERS, "t_pose", "T-pose", "\uD83E\uDDCD", "Assert dominance.").stays = true;

        press("rt", "RT", "", PhoneRuntime.RIGHT_TRIGGER, "Right trigger: shoots, clicks.");
        press("lt", "LT", "", PhoneRuntime.LEFT_TRIGGER, "Left trigger.");
        press("rg", "RG", "", PhoneRuntime.RIGHT_GRIP, "Right grip: holds things.");
        press("lg", "LG", "", PhoneRuntime.LEFT_GRIP, "Left grip: holds things.");
        press("upper", "B/Y", "", PhoneRuntime.B, "The upper button of the hand that holds the gun: B on the right one, Y on the left.").left = PhoneRuntime.Y;
        press("lower", "A/X", "", PhoneRuntime.A, "The lower button of that hand: A on the right one, X on the left.").left = PhoneRuntime.X;
        press("a", "A", "", PhoneRuntime.A, "A on the right controller.");
        press("b", "B", "", PhoneRuntime.B, "B on the right controller.");
        press("x", "X", "", PhoneRuntime.X, "X on the left controller.");
        press("y", "Y", "", PhoneRuntime.Y, "Y on the left controller.");
        press("l3", "L3", "", PhoneRuntime.LEFT_STICK, "Pressing the left stick: often runs.");
        press("r3", "R3", "", PhoneRuntime.RIGHT_STICK, "Pressing the right stick: often crouches.");
        press("menu", "Menu", "", PhoneRuntime.MENU, "The left controller's menu button.");
        add(new Doing("wait", "Wait", "\u23F3", null, Kind.WAIT, How.ONCE, null, -1, -1, "A pause between two things."));
    }

    private static void pocket(String id, String name, String face, String about) { once(POCKETS, id, name, face, about).own = true; }
}
