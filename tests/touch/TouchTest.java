// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;
import android.hardware.SensorManager;
import android.os.SystemClock;
import android.view.Display;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.lang.reflect.Field;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Random;
import java.util.Set;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.function.BooleanSupplier;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Fingers on the real touch controls, and what a game sees of it. run.sh starts it. */
public final class TouchTest {
    private static int checks, wrong;
    private static String now = "";
    private static void check(boolean right, String what) {
        checks++;
        if (right) return;
        wrong++;
        System.out.println("FAIL " + now + ": " + what);
    }
    private static void same(Object seen, Object wanted, String what) { check(wanted.equals(seen), what + ": " + seen + ", not " + wanted); }

    private interface Test { void run() throws Exception; }
    private static void test(String name, Test test) {
        now = name;
        long began = System.nanoTime();
        try {
            clean();
            test.run();
        } catch (Exception | StackOverflowError e) {
            check(false, "it broke");
            e.printStackTrace(System.out);
        }
        if (System.nanoTime() - began > 5_000_000_000L) System.out.println(name + " took " + (System.nanoTime() - began) / 1_000_000_000L + " s");
    }

    public static void main(String[] args) throws Exception {
        numbers(Files.readString(Path.of(args[0])));
        test("every tap counts", TouchTest::everyTap);
        test("random fingers", () -> randomFingers(4000));
        PhoneRuntime.real = true;
        test("fists", TouchTest::fists);
        test("aiming", TouchTest::aiming);
        test("steering", TouchTest::steering);
        test("combos", TouchTest::combos);
        test("recordings", TouchTest::recordings);
        test("what a hand holds", TouchTest::holding);
        test("two at once", TouchTest::twoAtOnce);
        test("blades", TouchTest::blades);
        test("the cross", TouchTest::cross);
        test("one hand", TouchTest::oneHand);
        PhoneRuntime.real = false;
        test("a game's own settings", TouchTest::settings);
        test("who had the version before", TouchTest::before);
        test("the button maker", TouchTest::maker);
        test("the button maker's screen", TouchTest::makerScreen);
        System.out.println(checks + " checks, " + wrong + " wrong");
        System.exit(wrong > 0 ? 1 : 0);
    }

    /** The stand-in for the native half has the real one's numbers. */
    private static void numbers(String source) throws IllegalAccessException {
        now = "PhoneRuntime.java";
        Matcher found = Pattern.compile("([A-Z][A-Z_]+|[ABXY]) = (\\d+)").matcher(source);
        int seen = 0;
        while (found.find()) for (Field field : PhoneRuntime.class.getDeclaredFields()) if (field.getName().equals(found.group(1)) && field.getType() == int.class) {
            same(field.getInt(null), Integer.parseInt(found.group(2)), field.getName());
            seen++;
        }
        check(seen > 35, "only " + seen + " numbers");
    }

    // --- The controls on a screen, and fingers -------------------------------------------------------
    private static final int WIDE = 2288, HIGH = 1056;  // 832 x 384 dp
    private static final float DP = 2.75f;
    private static final Context CONTEXT = new Context();
    private static PhoneSettings settings;
    private static PhoneControls controls;
    private static boolean menu;
    private static final TreeMap<Integer, float[]> DOWN = new TreeMap<>();
    private static double frame;
    private static float tilt = Float.NaN;  // of the phone, which it says fifty times a second
    private static long tilted;

    private static void clean() throws IOException {
        SystemClock.forget();
        DOWN.clear();
        Context.PREFERENCES.clear();
        Context.data = Files.createTempDirectory("touch").toFile();
        Context.data.deleteOnExit();
        GameContext.game = null;
        GameContext.about = null;
        GameContext.remote = false;
        Display.rotation = Surface.ROTATION_90;
        tilt = Float.NaN;
        PhoneRuntime.tries = false;
        PhoneRuntime.letAll();
        PhoneRuntime.recenter();
        SystemClock.pass(1000);
    }
    /** As the library's button maker does: without a game. */
    private static void show(Profile profile) {
        settings = new PhoneSettings(CONTEXT, profile);
        settings.apply();
        controls = new PhoneControls(CONTEXT, settings, () -> menu = true);
        controls.size(WIDE, HIGH);
        frame = SystemClock.uptimeMillis();
        PhoneRuntime.letAll();
        pass(400);
    }
    private static Profile profile(String text) { return Profile.read("test", "Pocket VR controls 1\n" + text, false); }
    private static Object get(Object of, String field) {
        try {
            Field found = of.getClass().getDeclaredField(field);
            found.setAccessible(true);
            return found.get(of);
        } catch (ReflectiveOperationException e) {
            throw new IllegalStateException(e);
        }
    }
    @SuppressWarnings("unchecked") private static List<PhoneControls.Item> items() { return (List<PhoneControls.Item>) get(controls, "items"); }
    private static PhoneControls.Item item(String name) {
        for (PhoneControls.Item item : items()) if (item.name().equals(name)) return item;
        throw new IllegalArgumentException("no " + name);
    }
    private static float[] at(String name) { return new float[] {item(name).x, item(name).y}; }

    private static void send(int action, int id, int flags) {
        MotionEvent event = new MotionEvent();
        event.action = action;
        event.flags = flags;
        event.ids = new int[DOWN.size()];
        event.xs = new float[DOWN.size()];
        event.ys = new float[DOWN.size()];
        int i = 0;
        for (Map.Entry<Integer, float[]> one : DOWN.entrySet()) {
            if (one.getKey() == id) event.index = i;
            event.ids[i] = one.getKey();
            event.xs[i] = one.getValue()[0];
            event.ys[i++] = one.getValue()[1];
        }
        controls.onTouchEvent(event);
    }
    private static void down(int id, float... at) {
        DOWN.put(id, at.clone());
        send(DOWN.size() == 1 ? MotionEvent.ACTION_DOWN : MotionEvent.ACTION_POINTER_DOWN, id, 0);
    }
    private static void to(int id, float x, float y) {
        DOWN.put(id, new float[] {x, y});
        send(MotionEvent.ACTION_MOVE, id, 0);
    }
    /** So many dp in so many milliseconds. */
    private static void slide(int id, float right, float up, int millis) {
        float[] from = DOWN.get(id).clone();
        int steps = Math.max(1, millis / 8);
        for (int i = 1; i <= steps; i++) {
            pass(8);
            to(id, from[0] + right * DP * i / steps, from[1] - up * DP * i / steps);
        }
    }
    private static void up(int id) { up(id, 0); }
    private static void up(int id, int flags) {
        send(DOWN.size() == 1 ? MotionEvent.ACTION_UP : MotionEvent.ACTION_POINTER_UP, id, flags);
        DOWN.remove(id);
    }
    private static void tap(String name) { tap(0, at(name)); }
    private static void tap(int id, float... at) {
        down(id, at);
        pass(60);
        up(id);
    }

    // --- What the game sees, 72 times a second -----------------------------------------------------------
    private static final class Hand { double trigger, grip, stickX, stickY, x, y, z, speed; }
    private static final Hand[] HANDS = {new Hand(), new Hand()};
    private static double headX, headY;
    private static Runnable seen = () -> {};

    private static void pass(double millis) {
        double until = SystemClock.uptimeMillis() + millis;
        while (true) {
            double next = Math.min(frame, until);
            if (!Float.isNaN(tilt)) next = Math.min(next, tilted + 20);
            SystemClock.pass(Math.max(0, Math.round(next) - SystemClock.uptimeMillis()));
            long now = SystemClock.uptimeMillis();
            if (!Float.isNaN(tilt) && now >= tilted + 20) {
                tilted = now;
                controls.tilted(tilt);
            }
            if (now >= Math.round(frame)) {
                frame += 1000 / 72.;
                if (PhoneRuntime.real) look(now);
            }
            if (now >= Math.round(until)) return;
        }
    }
    private static void look(long now) {
        String[] all = PhoneRuntime.GAME.ask("at " + now * 1_000_000L).split(" ");
        double[] n = new double[all.length];
        for (int i = 0; i < n.length; i++) n[i] = Double.parseDouble(all[i]);
        headX = n[0];
        headY = n[1];
        for (int hand = 0; hand < 2; hand++) {
            Hand h = HANDS[hand];
            int i = 3 + 8 * hand;
            h.trigger = n[i];
            h.grip = n[i + 1];
            h.stickX = n[i + 2];
            h.stickY = n[i + 3];
            h.x = n[i + 4];
            h.y = n[i + 5];
            h.z = n[i + 6];
            h.speed = n[i + 7];
        }
        seen.run();
    }
    /** How often this begins to be so. */
    private static int times(BooleanSupplier so, Runnable meanwhile) {
        int[] count = {0};
        boolean[] was = {so.getAsBoolean()};
        seen = () -> {
            boolean is = so.getAsBoolean();
            if (is && !was[0]) count[0]++;
            was[0] = is;
        };
        meanwhile.run();
        seen = () -> {};
        return count[0];
    }
    private static boolean ever(BooleanSupplier so, Runnable meanwhile) { return so.getAsBoolean() || times(so, meanwhile) > 0; }

    // --- The tests ---------------------------------------------------------------------------------------
    private static final Pattern BEGINS = Pattern.compile("(begin|poke|reach|look|recenter|button 0 ([014-9]|10) 1).*");
    private static long begun() { return PhoneRuntime.GAME.did.stream().filter(line -> BEGINS.matcher(line).matches()).count(); }

    /** Tapped again and again, each button does the same each time. */
    private static void everyTap() {
        for (Profile profile : Profiles.builtIn()) {
            show(profile);
            settings.pads = true;
            for (Profile.Pad pad : profile.pads) {
                Profile.Action tap = pad.does(Profile.Gesture.TAP);
                if (tap == null || tap.first().kind == Doing.Kind.WRIST) continue;  // (a wrist turns when the phone does)
                long[] did = new long[4];
                for (int i = 0; i < did.length; i++) {
                    long before = begun();
                    tap(pad.id);
                    pass(1500);
                    did[i] = begun() - before;
                }
                check(did[0] > 0 && (pad.stays ? did[1] == 0 && did[2] == did[0] : did[1] == did[0] && did[2] == did[0] && did[3] == did[0]), profile.id + "/" + pad.id + " did " + Arrays.toString(did));
                controls.letGo(true);
                PhoneRuntime.now().buttons[PhoneRuntime.LEFT_GRIP] = PhoneRuntime.now().buttons[PhoneRuntime.RIGHT_GRIP] = 0;
            }
        }
    }

    private static void fists() {
        show(Profiles.builtIn("boxing"));
        double z = HANDS[1].z;
        same(times(() -> HANDS[1].z < z - 0.2, () -> {
            for (int i = 0; i < 8; i++) {
                tap("right");
                pass(440);
            }
        }), 8, "punches of eight taps, two a second");
        for (String way : new String[] {"left", "up", "down"}) same(times(() -> HANDS[1].speed > 2.5, () -> {
            down(0, at("right"));
            slide(0, way.equals("left") ? -30 : 0, way.equals("up") ? 30 : way.equals("down") ? -30 : 0, 60);
            up(0);
            pass(900);
        }) > 0, true, "a swipe " + way);
    }

    private static void aiming() {
        show(Profiles.builtIn("shooter"));
        down(0, at("rightTrigger"));
        pass(100);
        down(1, at("aim"));
        pass(300);
        check(HANDS[1].trigger == 1 && Math.abs(HANDS[1].x) < 0.01, "it fires on while the gun comes up");
        up(0);
        pass(50);
        same(HANDS[1].trigger, 0.0, "the trigger after the thumb is gone");
        same(times(() -> HANDS[1].trigger > 0.5, () -> {
            for (int i = 0; i < 5; i++) {
                tap(2, WIDE / 2f, HIGH / 2f);
                pass(200);
            }
        }), 5, "shots of five taps while aiming");
        up(1);
        pass(600);
        check(Math.abs(HANDS[1].x) > 0.05, "the gun comes down");
        // The magazine's button is on the controller that holds the gun.
        for (int hand = 1; hand >= 0; hand--) {
            // With the other hand at its front, too, the gun stays where it is.
            if (hand == 1) {
                tap("rightGrip");
                tap("hands");
                pass(800);
                double[] far = {0};
                double x = HANDS[1].x, y = HANDS[1].y, z = HANDS[1].z;
                times(() -> {
                    far[0] = Math.max(far[0], Math.sqrt((HANDS[1].x - x) * (HANDS[1].x - x) + (HANDS[1].y - y) * (HANDS[1].y - y) + (HANDS[1].z - z) * (HANDS[1].z - z)));
                    return false;
                }, () -> {
                    tap("reload");
                    pass(2500);
                });
                check(far[0] < 0.03, "the gun moves by " + far[0] + " m while it is reloaded");
                tap("hands");
                tap("rightGrip");
                pass(500);
            }
            tap(hand == 1 ? "rightGrip" : "leftGrip");
            pass(300);
            PhoneRuntime.GAME.did.clear();
            tap("reload");
            pass(2500);
            check(PhoneRuntime.GAME.did.contains("button 0 " + (hand == 1 ? PhoneRuntime.B : PhoneRuntime.Y) + " 1.0"), "the magazine drops from hand " + hand);
            same(HANDS[hand].grip, 1.0, "the gun stays in hand " + hand);
            tap(hand == 1 ? "rightGrip" : "leftGrip");
            pass(300);
        }
    }

    private static void steering() {
        show(Profiles.builtIn("driving"));
        tilt = 0;
        tap("wheel");
        pass(500);
        check(HANDS[0].grip == 1 && HANDS[1].grip == 1, "both hands hold the wheel");
        down(0, at("leftStick"));
        slide(0, 40, 0, 40);
        pass(1000);
        check(HANDS[0].y - HANDS[1].y > 0.2, "the thumb turns the wheel although the phone is level: " + (HANDS[0].y - HANDS[1].y));
        up(0);
        pass(500);
        check(Math.abs(HANDS[0].y - HANDS[1].y) < 0.02, "it goes back");
        tilt = 0.6f;
        pass(500);
        check(Math.abs(HANDS[0].y - HANDS[1].y) > 0.15, "tilting the phone turns it");
        tilt = 0;
        pass(500);
        // A hand that reaches or pokes comes back to it.
        double z = HANDS[0].z;
        down(0, at("reach"));
        pass(400);
        up(0);
        pass(1200);
        check(HANDS[0].grip == 1 && Math.abs(HANDS[0].z - z) < 0.03, "the left hand is on the wheel again");
        check(ever(() -> Math.min(HANDS[0].z, HANDS[1].z) < -0.55, () -> {
            tap("poke");
            pass(400);
        }), "a finger pokes from the wheel");
        pass(1200);
        check(HANDS[0].grip == 1 && HANDS[1].grip == 1, "and both hands are back");
        tap("wheel");
        pass(800);
        check(HANDS[0].grip == 0 && HANDS[1].grip == 0, "a second tap lets go");
        tap("stick");
        pass(600);
        z = HANDS[1].z;
        down(0, at("leftStick"));
        slide(0, 0, 45, 40);
        pass(600);
        check(HANDS[1].z < z - 0.1, "the thumb pushes a plane's stick ahead");
        up(0);
    }

    private static void combos() {
        show(profile("button one\nat right 290 92\ntap slash > slash > slash\nbutton two\nat right 280 156\ntap chop > stab\nbutton three\nat left 268 88\ntap throw > hip\nbutton four\nat left 268 150\ntap crouch 600\nstays yes"));
        same(times(() -> HANDS[1].speed > 4 && Math.abs(HANDS[1].x) < 0.15, () -> {
            tap("one");
            pass(1800);
        }), 3, "three slashes in a row");
        double[] lowest = {0}, furthest = {0};
        times(() -> {
            lowest[0] = Math.min(lowest[0], HANDS[1].y);
            furthest[0] = Math.min(furthest[0], HANDS[1].z);
            return false;
        }, () -> {
            tap("two");
            pass(2500);
        });
        check(lowest[0] < -0.45 && furthest[0] < -0.6, "a chop, then a stab: down to " + lowest[0] + ", out to " + furthest[0]);
        tap("rightGrip");
        pass(300);
        same(HANDS[1].grip, 1.0, "something is in the hand");
        boolean[] flew = {false};
        double[] hip = {0};
        times(() -> {
            if (HANDS[1].grip == 0 && HANDS[1].z < -0.2 && HANDS[1].speed > 2) flew[0] = true;
            hip[0] = Math.min(hip[0], HANDS[1].y);
            return false;
        }, () -> {
            tap("three");
            pass(2500);
        });
        check(flew[0], "it is thrown");
        check(hip[0] < -0.6, "then the hand goes to the hip");
        // One thing that ends by itself, on a button that a tap keeps on otherwise.
        for (int i = 0; i < 3; i++) {
            check(ever(() -> headY < 1.1, () -> {
                tap("four");
                pass(500);
            }), "down, tap " + (i + 1));
            pass(1500);
            check(headY > 1.55 && !item("four").kept, "and up by itself");
        }
    }

    private static void recordings() {
        show(Profiles.builtIn("standard"));
        // Walking, and still at it when it is stopped.
        controls.body().record();
        down(0, at("leftStick"));
        slide(0, 0, 50, 80);
        pass(500);
        String walk = controls.body().stop().toString();
        up(0);
        // A hand on the screen that drops what it held.
        tap("rightGrip");
        tap("mode");
        controls.body().record();
        down(0, WIDE * 0.75f, HIGH * 0.3f);
        slide(0, 30, 30, 200);
        tap(1, at("rightGrip"));
        pass(100);
        up(0);
        String drop = controls.body().stop().toString();
        tap("mode");
        check(walk.contains("s0,0,0") && drop.contains("b3,0"), "what was recorded: " + walk + " and " + drop);
        controls.body().record();
        down(0, at("leftGrip"));
        pass(400);
        String closed = controls.body().stop().toString();
        up(0);
        show(profile("tape r1 " + walk + "\ntape r2 " + drop + "\ntape r3 " + closed + "\nbutton walk1\nat right 290 92\ntap tape:r1\nbutton drop1\nat right 280 156\ntap tape:r2\nbutton close1\nat left 268 88\ntap tape:r3"));
        check(ever(() -> HANDS[0].stickY > 0.8, () -> {
            tap("walk1");
            pass(400);
        }), "it walks again");
        pass(1000);
        same(HANDS[0].stickY, 0.0, "the stick after the recording");
        tap("rightGrip");
        pass(300);
        tap("drop1");
        pass(1500);
        check(HANDS[1].grip == 0 && !item("rightGrip").latched, "what a tap had put into the hand falls as it did then");
        tap("close1");
        pass(1000);
        check(HANDS[0].grip == 1 && item("leftGrip").latched, "a hand that was closed at the end stays closed");
        tap("leftGrip");
        pass(100);
        same(HANDS[0].grip, 0.0, "and opens by its button");
        // Cut short.
        tap("walk1");
        pass(200);
        controls.letGo(false);
        pass(300);
        same(HANDS[0].stickY, 0.0, "the stick when a menu opened");
    }

    private static void holding() throws IOException {
        show(Profiles.builtIn("standard"));
        tap("rightGrip");
        pass(200);
        same(HANDS[1].grip, 1.0, "a tap closes the hand");
        // Android takes a touch back that was the palm's.
        down(0, at("rightGrip"));
        pass(100);
        up(0, MotionEvent.FLAG_CANCELED);
        pass(100);
        check(HANDS[1].grip == 1 && item("rightGrip").latched, "a palm does not open it");
        // A menu, and nothing falls meanwhile.
        check(!ever(() -> HANDS[1].grip == 0, () -> {
            controls.letGo(false);
            pass(200);
        }), "it stays closed while the menu opens");
        // The other hand reaches and pokes.
        for (String name : new String[] {"reach", "poke"}) {
            show(Profiles.builtIn("adventure"));
            tap("leftGrip");
            pass(200);
            check(!ever(() -> HANDS[0].grip == 0, () -> {
                down(0, at(name));
                pass(500);
                up(0);
                pass(500);
            }), "it is not dropped to " + name);
            tap("leftGrip");
            pass(100);
        }
        // Another profile that has no buttons to open it with.
        show(Profiles.builtIn("standard"));
        tap("rightGrip");
        pass(100);
        controls.load(Profiles.builtIn("climbing"));
        pass(200);
        same(HANDS[1].grip, 1.0, "a profile with grips keeps it");
        controls.load(Profiles.builtIn("rhythm"));
        pass(200);
        same(HANDS[1].grip, 1.0, "one without them, too");
        tap("rightGrip");
        pass(200);
        same(HANDS[1].grip, 0.0, "its button is there until the hand is open");
        tap("rightGrip");
        pass(200);
        same(HANDS[1].grip, 0.0, "and then it is gone");
        // The gamepad's button, let go, opens the hand, too.
        controls.load(Profiles.builtIn("standard"));
        tap("rightGrip");
        pass(100);
        controls.close(1, false);
        pass(100);
        same(HANDS[1].grip, 0.0, "opened by a gamepad");
        tap("rightGrip");
        pass(100);
        same(HANDS[1].grip, 1.0, "the next tap closes again");
    }

    private static void twoAtOnce() {
        show(Profiles.builtIn("rhythm"));
        down(0, at("duck2"));
        pass(500);
        double low = headY;
        check(low < 1.3, "ducked");
        down(1, at("duck"));
        pass(200);
        up(0);
        pass(600);
        check(Math.abs(headY - low) < 0.05, "still ducked by the other button: " + headY);
        up(1);
        pass(800);
        check(headY > 1.55, "up again");
        show(Profiles.builtIn("shooter"));
        down(0, at("leanl"));
        pass(300);
        down(1, at("leanr"));
        pass(100);
        up(0);
        pass(500);
        check(headX > 0.3, "leaning to the side that is still held");
        up(1);
        pass(600);
        check(Math.abs(headX) < 0.02, "upright");
        // Two fingers on one button.
        float[] at = at("rightTrigger");
        down(0, at);
        down(1, at[0] + 10, at[1]);
        pass(100);
        up(0);
        pass(100);
        same(HANDS[1].trigger, 1.0, "the second finger holds it");
        up(1);
        pass(100);
        same(HANDS[1].trigger, 0.0, "and lets it go");
    }

    private static void blades() {
        show(Profiles.builtIn("rhythm"));
        float x = WIDE - 201 * DP, y = HIGH / 2f;
        same(times(() -> HANDS[1].speed > 5, () -> {
            down(0, x, y);
            slide(0, 0, 40, 40);
            up(0);
            pass(700);
        }) > 0, true, "a swipe cuts");
        same(ever(() -> HANDS[1].speed > 5, () -> {
            down(0, x, y);
            pass(600);
        }), false, "a thumb that rests on the glass cuts");
        same(times(() -> HANDS[1].speed > 5, () -> slide(0, 0, -40, 40)) + times(() -> HANDS[1].speed > 5, () -> pass(100)) > 0, true, "and the swipe down that follows");
        up(0);
        pass(900);
        same(times(() -> HANDS[1].speed > 5, () -> {
            tap(0, x, y);
            pass(600);
        }) > 0, true, "a tap in a song cuts, too");
        pass(4000);
        same(times(() -> HANDS[1].trigger > 0.5, () -> {
            tap(0, WIDE * 0.6f, y);
            pass(600);
        }), 1, "in a menu it clicks");
    }

    private static void cross() {
        show(Profiles.builtIn("sport"));
        tap("rightGrip");
        pass(200);
        down(0, at("dart"));
        pass(400);
        slide(0, 0, 15, 60);
        pass(200);
        up(0);
        pass(900);
        same(HANDS[1].grip, 0.0, "aimed a little higher, the dart flies");
        tap("rightGrip");
        pass(300);
        same(HANDS[1].grip, 1.0, "another one");
        for (String name : new String[] {"dart", "stroke"}) {
            float[] from = at(name);
            down(0, from);
            pass(30);
            if (name.equals("stroke")) slide(0, 30, 0, 60);  // drawn back by a swipe
            pass(400);
            controls.onDraw(new android.graphics.Canvas());
            float[] cross = {(Float) get(controls, "cancelX"), (Float) get(controls, "cancelY")};
            check(Math.hypot(cross[0] - from[0], cross[1] - from[1]) > 140 * controls.unit(), "the cross is away from " + name);
            PhoneRuntime.GAME.did.clear();
            slide(0, (cross[0] - DOWN.get(0)[0]) / DP, (DOWN.get(0)[1] - cross[1]) / DP, 200);
            pass(200);
            up(0);
            pass(900);
            check(did("cancel") == 1 && did("end") == 0 && did("begin") == 0 && HANDS[1].grip == 1, name + " is taken back on the cross");
        }
        // Held longer, a stroke on a button with swipes waits as well.
        PhoneRuntime.recenter();
        PhoneRuntime.GAME.did.clear();
        down(0, at("stroke"));
        pass(1200);
        check(did("begin") == 1 && did("end") == 0 && HANDS[1].x > 0.3 && HANDS[1].z > -0.3, "it is drawn back to " + HANDS[1].x + ", " + HANDS[1].z);
        check(ever(() -> HANDS[1].z < -0.4 && HANDS[1].speed > 2.5, () -> {
            up(0);
            pass(600);
        }), "and strikes when it is let go");
    }
    private static long did(String what) { return PhoneRuntime.GAME.did.stream().filter(line -> line.startsWith(what + " ")).count(); }

    private static void oneHand() {
        Profile gallery = Profiles.builtIn("gallery");
        show(gallery);
        check(ever(() -> HANDS[0].trigger > 0.5, () -> {
            tap(0, WIDE * 0.3f, HIGH * 0.4f);
            pass(300);
        }), "each side has its gun");
        gallery.choose(Profile.ONE, 1);
        show(gallery);
        check(ever(() -> HANDS[1].trigger > 0.5 && HANDS[1].x < -0.1, () -> {
            tap(0, WIDE * 0.3f, HIGH * 0.4f);
            pass(300);
        }), "one gun points at the left side, too");
    }

    // --- A game's own settings ----------------------------------------------------------------------------
    private static Game game(String name, String label, boolean arms) throws IOException {
        File home = new File(Game.all(Context.data), name);
        home.mkdirs();
        new File(home, "game.apk").createNewFile();
        Game.write(home, name, label, "x.Screen", null, new ArrayList<>(), new ArrayList<>(), new ArrayList<>(), new HashMap<>(), false, false, false, arms, false, false);
        return Game.read(home);
    }
    private static SharedPreferences store() { return CONTEXT.getSharedPreferences("flat_phone", 0); }
    /** As PhoneScreen does. */
    private static void play(Game game) {
        GameContext.game = game;
        settings = new PhoneSettings(CONTEXT);
        settings.apply();
        controls = new PhoneControls(CONTEXT, settings, () -> menu = true);
        controls.size(WIDE, HIGH);
        frame = SystemClock.uptimeMillis();
    }
    private static PadEditor editor;
    private static Profile done;
    private static void edit() {
        done = null;
        Profile now = settings.profile().builtIn ? settings.whole(WIDE, HIGH, controls.unit()) : settings.profile();
        editor = new PadEditor(CONTEXT, controls, now, null, changed -> {
            editor = null;
            done = changed;
            try {
                if (changed == null) settings.reload();
                else if (Profiles.builtIn(changed.id) != null) {
                    String name = Profiles.unusedName(Context.data, changed.name + " for " + settings.game().label);
                    Profile own = changed.copy(Profiles.unused(Context.data, name), name);
                    Profiles.save(Context.data, own);
                    Profiles.choose(Context.data, settings.game().name, own.id);
                    settings.playWhole(own);
                } else {
                    Profiles.save(Context.data, changed);
                    settings.reload();
                }
            } catch (IOException e) {
                throw new IllegalStateException(e);
            }
            controls.load(settings.profile());
        });
        editor.size(WIDE, HIGH);
    }

    private static void settings() throws IOException {
        play(game("a.b", "Unknown", false));
        same(settings.profile().id, "standard", "an unknown game");
        check(settings.news().contains("Standard") && settings.news() == null, "it is told once");
        settings.leftStick = PhoneRuntime.STICK_WALKS;
        settings.latchGrips = false;
        settings.crouch = 0.45f;
        settings.save();
        edit();
        click("\u25B6 Try");
        tap("moves");
        check(settings.pads, "the buttons come while it is tried");
        click("\u270E Go on changing");
        click("Cancel");
        check(done == null && settings.leftStick == PhoneRuntime.STICK_WALKS && !settings.latchGrips && Math.abs(settings.crouch - 0.45f) < 0.001f, "what was chosen for this game is still there");
        // Another profile: the changes were the other one's.
        Profiles.choose(Context.data, "a.b", "shooter");
        check(settings.stale(), "it was changed in the library");
        settings.reload();
        check(settings.leftStick == PhoneRuntime.STICK_GAME && settings.latchGrips && settings.profile().id.equals("shooter"), "as the other profile has it");
        settings.crouch = 0.45f;
        settings.save();
        // From a ready-made one, with all that is changed for this game, comes one of the player's own.
        edit();
        click("Hands");
        click("Tilting the phone");
        click("\u2713");
        click("\u25B6 Try");
        check(settings.tilt && controls.feelsTilt(), "a changed choice counts while it is tried");
        click("\u270E Go on changing");
        click("\u2713 Done");
        same(settings.profile().name, "Shooter for Unknown", "a profile for this game");
        check(settings.tilt && Math.abs(settings.profile().number(Profile.CROUCH) - 0.45f) < 0.001f && !store().contains("crouch"), "it has what was changed");
        // Two games with one profile: what is changed for one of them stays out of it.
        String own = settings.profile().id;
        settings.leftStick = PhoneRuntime.STICK_WALKS;
        settings.save();
        edit();
        click("Hands");
        click("Hands rest");
        click("\u2713");
        click("\u2713 Done");
        check(settings.leftStick == PhoneRuntime.STICK_WALKS && Profiles.get(Context.data, own).way(Profile.STICK) == 0, "the walking stick is this game's alone");
        same(Profiles.get(Context.data, own).way(Profile.STANCE), 0, "after the last way comes the first");
        // A game for bare hands climbs and walks by itself, unless the player does not want that.
        Context.PREFERENCES.clear();
        FeatureInfo hands = new FeatureInfo();
        hands.name = "oculus.software.handtracking";
        hands.flags = FeatureInfo.FLAG_REQUIRED;
        GameContext.about = new PackageInfo();
        GameContext.about.reqFeatures = new FeatureInfo[] {hands};
        play(game("c.d", "Bare", false));
        check(settings.climbs && settings.leftStick == PhoneRuntime.STICK_WALKS && settings.hands == 1, "bare hands");
        settings.climbs = false;
        settings.leftStick = PhoneRuntime.STICK_GAME;
        settings.save();
        edit();
        click("\uFF0B Add");
        click("Crouch");
        click("Use this");
        click("\u2713");
        click("\u2713 Done");
        check(done != null && !settings.climbs && settings.leftStick == PhoneRuntime.STICK_GAME, "what the player switched off stays off");
    }

    /** Version 0.1.53 knew no profiles. It kept all choices, and where each button was. */
    private static void before() throws IOException {
        store().edit().putInt("leftStick", 0).putBoolean("latchGrips", true).putBoolean("climbs", false).putBoolean("moves", false).putInt("hiddenMoves", 0).putFloat("fov", 80).apply();
        play(game("a.b", "Zombie Shooter", false));
        check(settings.profile().id.equals("shooter") && settings.fov == 80 && settings.leftStick == 0 && Profiles.own(Context.data).isEmpty(), "who had changed no button gets the new ones");
        Context.PREFERENCES.clear();
        store().edit().putInt("leftStick", 2).putBoolean("latchGrips", false).putBoolean("climbs", true).putBoolean("moves", true).putInt("hiddenMoves", 0b100010).putFloat("throw.x", 0.5f).putFloat("throw.y", 0.6f)
                .putFloat("rightTrigger.x", 0.8f).putFloat("rightTrigger.y", 0.3f).apply();
        play(game("com.x.gorilla", "Gorilla Fun", false));
        same(settings.profile().name, "Gorilla Fun as before", "who had finds them again");
        check(settings.pads && settings.climbs && !settings.latchGrips && settings.leftStick == PhoneRuntime.STICK_SWINGS_ARMS, "with what was chosen");
        check(Math.abs(item("throw").x - 0.5f * WIDE) < 2 && Math.abs(item("throw").y - 0.6f * HIGH) < 2 && Math.abs(item("rightTrigger").x - 0.8f * WIDE) < 2 && Math.abs(item("rightTrigger").y - 0.3f * HIGH) < 2, "where they were");
        check(settings.profile().pad("slash") == null && settings.profile().pad("wrist") == null && settings.profile().pad("punch") != null, "without those that were hidden");
        for (String key : store().getAll().keySet()) check(!key.endsWith(".x") && !key.startsWith("hidden") && !key.equals("moves"), "left over: " + key);
        play(GameContext.game);
        check(settings.profile().name.equals("Gorilla Fun as before") && Profiles.own(Context.data).size() == 1, "once");
    }

    // --- The button maker ----------------------------------------------------------------------------------
    private static View find(View in, String text) {
        if (in instanceof TextView && ((TextView) in).getText().toString().equals(text) || in.about != null && (in.about.toString().equals(text) || in.about.toString().startsWith(text + ". "))) return in;
        if (in instanceof ViewGroup) for (View one : ((ViewGroup) in).children) {
            View found = find(one, text);
            if (found != null) return found;
        }
        return null;
    }
    private static void words(View in, List<String> out) {
        if (in instanceof TextView) out.add(((TextView) in).getText().toString());
        if (in instanceof ViewGroup) for (View one : ((ViewGroup) in).children) words(one, out);
    }
    private static void click(String text) {
        View found = find(editor, text);
        List<String> all = new ArrayList<>();
        if (found == null) words(editor, all);
        if (found == null) throw new IllegalStateException("no \"" + text + "\" among " + all);
        while (found.click == null) found = found.parent;
        found.click.onClick(found);
    }
    private static boolean there(String text) { return find(editor, text) != null; }

    private static void maker() {
        play(gameOr("com.x.guns", "Gun Range"));
        same(settings.profile().id, "shooter", "guns");
        tap("rightGrip");
        SystemClock.pass(100);
        edit();
        // What the figure tries does not go on in the game.
        for (String[] one : new String[][] {{"Guns", "Rapid"}, {"Controller buttons", "RG"}}) {
            click("\uFF0B Add");
            click(one[0]);
            click(one[1]);
            SystemClock.pass(700);
            PhoneRuntime.GAME.did.clear();
            click("Use this");
            SystemClock.pass(4000);
            check(PhoneRuntime.GAME.buttons[PhoneRuntime.RIGHT_GRIP] == 1 && PhoneRuntime.GAME.did.stream().noneMatch(line -> line.startsWith("button")), one[1] + " goes on in the game: " + PhoneRuntime.GAME.did);
            click("\u2713");
        }
        // A control goes back to where this profile has it.
        float[] usual = at("rightTrigger");
        down(0, usual);
        slide(0, -200, 80, 100);
        up(0);
        check(Math.hypot(at("rightTrigger")[0] - usual[0], at("rightTrigger")[1] - usual[1]) > 100, "it is dragged away");
        tap("rightTrigger");
        click("Back to its usual place");
        check(Math.hypot(at("rightTrigger")[0] - usual[0], at("rightTrigger")[1] - usual[1]) < 2, "back where Shooter has it");
        // Another tap for a ready-made button: its old name goes.
        click("\u2713");
        tap("reload");
        click("Tap");
        click("Guns");
        click("Pump");
        click("Use this");
        same(editor.profile().pad("reload").label(), "Pump", "its name");
        click("\u2713");
        // Recorded into a swipe.
        tap("crouch");
        click("Swipes, long press");
        click("Swipe up");
        click("\u25CF Record your own");
        click("\u25CF Start");
        tap("a");
        SystemClock.pass(200);
        click(findStop());
        same(editor.profile().pad("crouch").does(Profile.Gesture.UP).toString(), "tape:r1", "the recording is where it was wanted");
        check(editor.profile().tapes.size() == 1 && !there("Swipe any way"), "one recording");
        click("\u2713");
        // Six ways are enough for one button.
        tap("holsters");
        click("Swipes, long press");
        check(!there("Swipe any way") && there("Long press"), "four swipes leave none");
        click("\u2713");
        click("\u2713");
        // There is an end to them, and it is said.
        while (editor.profile().pads.size() < Profile.MOST_PADS) editor.profile().add(Profile.Action.of(Doing.of("jab")));
        click("\uFF0B Add");
        check(there("OK"), "no room for more");
        click("OK");
        click("Undo");
        click("Cancel");
        click("Forget them");
        check(done == null && settings.profile().id.equals("shooter") && controls.profile().pads.size() < Profile.MOST_PADS, "nothing was kept");
        // Buttons that come with Moves: a new one is there at once.
        play(gameOr("x.y", "Nothing Known"));
        edit();
        click("\uFF0B Add");
        click("Jump");
        click("Use this");
        click("\u2713");
        click("\u2713 Done");
        Profile.Pad jump = settings.profile().pads.get(settings.profile().pads.size() - 1);
        check(jump.label().equals("Jump") && jump.always && !settings.pads, "the new button");
        PhoneRuntime.GAME.did.clear();
        tap(jump.id);
        check(begun() > 0, "and it works");
        // Android takes a touch back in the middle of a drag.
        edit();
        down(0, at("a"));
        slide(0, 0, 60, 50);
        float[] put = at("a");
        send(MotionEvent.ACTION_CANCEL, 0, 0);
        DOWN.clear();
        check(Math.hypot(at("a")[0] - put[0], at("a")[1] - put[1]) < 2 && editor.children.get(0).alpha == 1, "it stays where it was dragged to");
        click("\u2713 Done");
    }
    private static String findStop() {
        List<String> all = new ArrayList<>();
        words(editor, all);
        for (String one : all) if (one.startsWith("\u25A0 Stop")) return one;
        throw new IllegalStateException("no Stop among " + all);
    }
    private static Game gameOr(String name, String label) {
        try {
            Context.PREFERENCES.clear();
            return game(name, label, false);
        } catch (IOException e) {
            throw new IllegalStateException(e);
        }
    }

    private static void makerScreen() throws Exception {
        for (String like : new String[] {"standard", "rhythm", "shooter"}) {
            Profiles.save(Context.data, Profiles.builtIn(like).copy("mine", "Mine"));
            Display.rotation = Surface.ROTATION_0;  // the phone is still upright while the screen opens
            EditorActivity screen = opened();
            same(screen.asked, -1, "asked while it opens");
            SystemClock.pass(500);
            Display.rotation = Surface.ROTATION_270;
            SystemClock.pass(1000);
            same(screen.asked, like.equals("rhythm") ? ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE : -1, "a phone that is tilted to play keeps its side, for " + like);
            click("\uFF0B Add");
            click("Jump");
            click("Use this");
            click("\u2713");
            int with = editor.profile().pads.size();
            // Away and back, or never.
            screen.onPause();
            same(Profiles.get(Context.data, "mine").pads.size(), with, "kept while another app is in front");
            screen.onResume();
            click("Cancel");
            click("Forget them");
            check(screen.finished && Profiles.get(Context.data, "mine").pads.size() == with - 1, "and as before when the player does not want it");
            screen.onPause();
            SystemClock.pass(500);
            screen.destroyed = true;
            SystemClock.pass(60_000);
            same(SensorManager.ONE.listeners(), 0, "sensors a minute after it was closed");
        }
        EditorActivity screen = opened();
        click("Hands");
        click("Left stick");
        click("\u2713");
        File full = new File(Context.data, "files/controls/mine.txt.new");
        full.mkdirs();  // nothing can be written there
        click("\u2713 Done");
        check(!screen.finished && there("\u2713 Done"), "it stays open when it cannot be saved");
        full.delete();
        click("\u2713 Done");
        check(screen.finished && Profiles.get(Context.data, "mine").way(Profile.STICK) == 1, "and saves when there is room");
    }
    private static EditorActivity opened() {
        EditorActivity screen = new EditorActivity();
        screen.intent = new Intent();
        screen.intent.extra = "mine";
        screen.onCreate(null);
        screen.onResume();
        controls = (PhoneControls) get(screen, "controls");
        editor = (PadEditor) get(screen, "editor");
        controls.size(WIDE, HIGH);
        editor.size(WIDE, HIGH);
        return screen;
    }

    // --- Random fingers -------------------------------------------------------------------------------------
    /** Whatever fingers and keys do: once they are gone, nothing stays on but what a tap keeps on. */
    private static void randomFingers(int episodes) {
        Map<String, Integer> kinds = new TreeMap<>();
        for (int seed = 0; seed < episodes; seed++) {
            String left;
            try {
                left = new Fingers(seed).play();
            } catch (RuntimeException | StackOverflowError e) {
                left = e + " at " + (e.getStackTrace().length == 0 ? "" : e.getStackTrace()[0]);
            }
            checks++;
            if (left != null && kinds.merge(left.replaceAll("\\d+", "N"), 1, Integer::sum) == 1) System.out.println("     fingers " + seed + ": " + left);
            SystemClock.forget();
        }
        for (Map.Entry<String, Integer> kind : kinds.entrySet()) check(false, kind.getValue() + " times: " + kind.getKey());
    }
    private static final class Fingers {
        private static final String TAPE = "0s0,0,1;50b3,1;100h1,0.2,0.2;200h1,0.3,0.4;300r1;400b3,0;500s0,0,0;600mcrouch 1;700ncrouch 1,0,0;800b1,1;900b1,0";
        private final Random random;
        private final Set<String> keys = new TreeSet<>();
        private boolean open;

        Fingers(int seed) { random = new Random(seed); }

        private Profile any() {
            List<Profile> all = Profiles.builtIn();
            Profile one = all.get(random.nextInt(all.size()));
            if (random.nextInt(3) == 0) return one;
            Profile out = one.copy("mine", "Mine");
            List<Doing> doings = new ArrayList<>();
            for (Doing doing : Doing.all()) doings.add(doing);
            out.tapes.put("r1", TAPE);
            for (int i = random.nextInt(6); i > 0; i--) {
                Profile.Pad pad = out.add(Profile.Action.of(doings.get(random.nextInt(doings.size()))));
                if (random.nextInt(4) == 0) pad.does.put(Profile.Gesture.TAP, Profile.Action.read("tape:r1" + (random.nextBoolean() ? " > jab" : "")));
                if (random.nextInt(3) == 0) {
                    StringBuilder text = new StringBuilder();
                    for (int n = 1 + random.nextInt(4); n > 0; n--)
                        text.append(text.length() == 0 ? "" : " > ").append(doings.get(random.nextInt(doings.size())).id).append(random.nextBoolean() ? "" : " " + random.nextInt(600));
                    pad.does.put(Profile.Gesture.TAP, Profile.Action.read(text.toString()));
                }
                if (random.nextInt(3) == 0) for (Profile.Gesture gesture : Profile.Gesture.values())
                    if (random.nextInt(3) == 0) pad.does.put(gesture, Profile.Action.of(doings.get(random.nextInt(doings.size()))));
                pad.stays = random.nextInt(3) == 0;
                pad.always = random.nextInt(3) == 0;
                pad.key = Profile.KEYS[random.nextInt(Profile.KEYS.length)];
            }
            if (random.nextInt(4) == 0) out.choose(Profile.CLIMBS, 1);
            if (random.nextInt(2) == 0) out.choose(Profile.FINGER, random.nextInt(5));
            if (random.nextInt(2) == 0) out.choose(Profile.START, 1);
            if (random.nextInt(4) == 0) out.choose(Profile.ONE, 1);
            if (random.nextInt(4) == 0) out.choose(Profile.GRIPS, 1);
            out.choose(Profile.PADS, 0);
            return Profile.read("mine", out.text(), false);
        }

        private void one() {
            int what = random.nextInt(100);
            if (open) {
                if (what < 30) open = false;
                else if (what < 45) controls.load(any());
                SystemClock.pass(random.nextInt(300));
                return;
            }
            if (what < 32 && DOWN.size() < 4) {
                int id = 0;
                while (DOWN.containsKey(id)) id++;
                PhoneControls.Item on = items().get(random.nextInt(items().size()));
                if (random.nextInt(10) > 6) down(id, random.nextInt(WIDE), random.nextInt(HIGH));
                else if (!on.isOptions() || random.nextInt(4) == 0) down(id, on.x + random.nextInt(9) - 4, on.y + random.nextInt(9) - 4);
            } else if (what < 60 && !DOWN.isEmpty()) {
                int id = new ArrayList<>(DOWN.keySet()).get(random.nextInt(DOWN.size())), steps = 1 + random.nextInt(8);
                float right = (random.nextInt(161) - 80) * DP, up = (random.nextInt(161) - 80) * DP;
                for (int i = 0; i < steps; i++) {
                    float[] at = DOWN.get(id);
                    to(id, at[0] + right / steps, at[1] - up / steps);
                    SystemClock.pass(8);
                }
            } else if (what < 85 && !DOWN.isEmpty()) {
                up(new ArrayList<>(DOWN.keySet()).get(random.nextInt(DOWN.size())), random.nextInt(12) == 0 ? MotionEvent.FLAG_CANCELED : 0);
                if (menu) opens();
            } else if (what < 87 && !DOWN.isEmpty()) {
                send(MotionEvent.ACTION_CANCEL, DOWN.firstKey(), 0);
                DOWN.clear();
            } else if (what < 93) {
                String key = Profile.KEYS[1 + random.nextInt(Profile.KEYS.length - 1)];
                boolean on = !keys.contains(key);
                controls.key(key, on);
                if (on) keys.add(key);
                else keys.remove(key);
            } else if (what < 95) opens();
            else if (what < 96) {  // another app, and back
                controls.letGo(true);
                PhoneRuntime.GAME.clear();
                DOWN.clear();
                keys.clear();
                SystemClock.pass(random.nextInt(1000));
                controls.back();
            } else if (what < 97 && controls.key("shake", true)) controls.key("shake", false);
            SystemClock.pass(random.nextInt(random.nextBoolean() ? 40 : 400));
        }
        private void opens() {
            controls.letGo(false);
            open = true;
            menu = false;
        }

        @SuppressWarnings("unchecked")
        String play() {
            menu = false;
            DOWN.clear();
            PhoneRuntime.GAME.clear();
            settings = new PhoneSettings(CONTEXT, any());
            controls = new PhoneControls(CONTEXT, settings, () -> menu = true);
            controls.size(WIDE, HIGH);
            for (int i = random.nextInt(60) + 5; i > 0; i--) one();
            while (!DOWN.isEmpty()) {
                up(DOWN.firstKey());
                SystemClock.pass(300);
            }
            for (String key : keys) controls.key(key, false);
            SystemClock.pass(20_000);

            List<String> left = new ArrayList<>();
            PhoneRuntime.Rig rig = PhoneRuntime.GAME;
            float[] pressed = new float[PhoneRuntime.BUTTONS];
            Set<Acts.Run> kept = new java.util.HashSet<>();
            Set<String> moves = new TreeSet<>();
            boolean reaches = false, wrist = false, rapid = false;
            for (PhoneControls.Item item : items()) {
                if (item.pressed) left.add(item.name() + " is pressed");
                if (item.latched) pressed[item.kind] = 1;
                if (!item.kept) continue;
                Doing doing = item.run == null ? null : item.run.doing();
                if (doing == null) {
                    left.add(item.name() + " is lit and does nothing");
                    continue;
                }
                kept.add(item.run);
                if (doing.kind == Doing.Kind.PRESS) pressed[doing.button(item.run.hand())] = 1;
                if (doing.kind == Doing.Kind.REACH) pressed[Acts.grip(item.run.hand())] = 1;
                if (doing.kind == Doing.Kind.MOVE) moves.add(doing.move + item.run.hand());
                reaches |= doing.kind == Doing.Kind.REACH;
                wrist |= doing.kind == Doing.Kind.WRIST;
                rapid |= doing.kind == Doing.Kind.RAPID;
            }
            for (Acts.Run run : (List<Acts.Run>) get(get(controls, "acts"), "runs")) if (!kept.contains(run)) left.add("something is still being done");
            if (!rapid && !Arrays.equals(pressed, rig.buttons)) left.add("pressed for the game: " + Arrays.toString(rig.buttons) + ", not " + Arrays.toString(pressed));
            for (int hand = 0; hand < 2; hand++) {
                if (rig.sticks[hand][0] != 0 || rig.sticks[hand][1] != 0) left.add("a stick is pushed");
                if (rig.held[hand]) left.add("a hand is held");
                if (rig.arms[hand] && !reaches) left.add("an arm reaches");
                if (rig.blades[hand]) left.add("a blade swings");
                if (rig.turned[hand] && !wrist) left.add("a wrist is turned");
            }
            if (wrist != controls.wrist() >= 0) left.add("the phone turns a wrist, or does not");
            if (!moves.equals(rig.moves.keySet())) left.add("moves " + rig.moves.keySet() + ", not " + moves);
            if (SystemClock.waiting() > 0 && !rapid && kept.isEmpty()) left.add("a clock runs");
            return left.isEmpty() ? null : String.join("; ", left);
        }
    }
}
