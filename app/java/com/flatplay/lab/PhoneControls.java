// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.Build;
import android.os.SystemClock;
import android.util.SparseArray;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * The touch controls over the game: a controller's sticks and buttons, the buttons
 * of the profile that the game is played with, and the rest of the screen. There a
 * drag turns the head and a tap points the right hand and pulls its trigger; with
 * the hands chosen, each half of the screen holds its hand where the finger is.
 */
@SuppressLint("ViewConstructor")
final class PhoneControls extends View implements Acts.Hands {
    interface Host {
        void openMenu();
    }
    /** Who changes the buttons while they are being changed (PadEditor). */
    interface Editor {
        void moving(Item item);
        void moved(Item item);
        /** Null: the empty part of the screen. */
        void tapped(Item item);
    }

    private static final int STICK = -1, MODE = -2, OPTIONS = -3, WALK = -4, SHOW_PADS = -5, PAD = -6;
    private static final long TAP_MILLIS = 220, LATCH_MILLIS = 250, AGAIN_MILLIS = 300, HOLD_MILLIS = 250;
    private static final float SLOP = 10, SWIPE = 18, TURN_BACK = 22;  // dp
    private static final Object[][] KINDS = {{"leftStick", STICK, 0, ""}, {"rightStick", STICK, 1, ""}, {"leftTrigger", PhoneRuntime.LEFT_TRIGGER, 0, "LT"},
            {"leftGrip", PhoneRuntime.LEFT_GRIP, 0, "LG"}, {"rightTrigger", PhoneRuntime.RIGHT_TRIGGER, 1, "RT"}, {"rightGrip", PhoneRuntime.RIGHT_GRIP, 1, "RG"},
            {"a", PhoneRuntime.A, 1, "A"}, {"b", PhoneRuntime.B, 1, "B"}, {"x", PhoneRuntime.X, 0, "X"}, {"y", PhoneRuntime.Y, 0, "Y"},
            {"leftClick", PhoneRuntime.LEFT_STICK, 0, "L3"}, {"rightClick", PhoneRuntime.RIGHT_STICK, 1, "R3"}, {"menu", PhoneRuntime.MENU, 0, "\u2261"},
            {"walk", WALK, 0, "Walk"}, {"mode", MODE, 0, "Look"}, {"options", OPTIONS, 0, "\u2699"}, {"moves", SHOW_PADS, 0, "Moves"}};
    static final int ACCENT = 0xffffc233;

    /** Something on the screen: a control of the app's own, or a button of the player's. */
    static final class Item {
        final Layout.Own own;
        final Profile.Pad pad;
        final int kind, hand;       // a PhoneRuntime button, or one of the above
        final String label;
        float x, y, r;              // pixels
        float dx, dy;               // a stick's tilt
        boolean pressed, latched;   // latched: a grip that a tap closed for good
        int touches;                // fingers that press it
        long since;
        Acts.Run run;               // what a button of the player's does right now
        boolean kept;               // it goes on until the next tap

        Item(Object[] about) {
            own = Layout.own((String) about[0]);
            pad = null;
            kind = (Integer) about[1];
            hand = (Integer) about[2];
            label = (String) about[3];
        }
        Item(Profile.Pad pad) {
            own = null;
            this.pad = pad;
            kind = PAD;
            hand = -1;
            label = pad.label();
        }
        String name() { return own != null ? own.name : pad.id; }
        boolean isOptions() { return kind == OPTIONS; }
    }

    // What one finger does.
    private static final class Finger {
        Item item;
        float startX, startY, x, y;
        float fromX, fromY, wayX, wayY;  // where the swipe it makes began, and its way
        long start;
        boolean moved, grabs;
        int hand = -1;    // the hand it holds
        int arm = -1;     // the arm it reaches and pulls with
        boolean idle;     // another finger had the button first
        boolean ends;     // it ends what a tap began
        boolean strokes;  // it swiped
        boolean blade;    // it draws strokes for the blade in that hand
        long fired;       // and when this one shot the gun in it
        Runnable waits;   // for a long press
    }

    private final PhoneSettings settings;
    private final Host host;
    private final float dp;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final SparseArray<Finger> fingers = new SparseArray<>();
    private final Map<String, Item> keyed = new HashMap<>();
    private final long[] lifted = new long[2];
    private final Body body = new Body();
    private List<Item> items = new ArrayList<>();
    private Profile profile;
    private Acts acts;
    private Editor editor;
    private Item picked;
    private boolean hands;
    private int wrist = -1;
    private float unit = 1, cancelX, cancelY, cancelR;
    private Item crossed;     // the button that the cross was placed for
    private boolean cancels;  // a finger is on the cross, which takes a throw back
    private float steerX, steerY, tilted;  // a wheel or a plane's stick: by the thumb, and by tilting the phone

    PhoneControls(Context context, PhoneSettings settings, Host host) {
        super(context);
        this.settings = settings;
        this.host = host;
        dp = context.getResources().getDisplayMetrics().density;
        line.setStyle(Paint.Style.STROKE);
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
        load(settings.profile());
    }

    /** Shows the buttons of this profile, also after it was changed. */
    void load(Profile profile) {
        boolean[] closed = {acts != null && grip(0).latched, acts != null && grip(1).latched};
        if (acts != null) letGo(true);
        if (profile != settings.profile() || editor != null) settings.show(profile);
        hands = settings.startHands;
        this.profile = profile;
        acts = new Acts(body, this, profile.tapes);
        String was = picked == null ? null : picked.name();
        items = new ArrayList<>();
        picked = null;
        for (Object[] about : KINDS) items.add(new Item(about));
        for (Profile.Pad pad : profile.pads) items.add(new Item(pad));
        for (Item item : items) if (item.name().equals(was)) picked = item;
        for (int hand = 0; hand < 2; hand++) grip(hand).latched = closed[hand];  // what they hold stays in them
        layoutControls();
    }
    Profile profile() { return profile; }
    Body body() { return body; }
    float unit() { return unit; }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) { layoutControls(); }

    void layoutControls() {
        float w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        // A narrow screen shrinks the whole pad rather than overlap its halves.
        unit = Layout.unit(w, h, dp, settings.scale);
        Layout.settle(profile, w, h, unit);
        for (Item c : items) {
            c.r = unit * (c.own != null ? Layout.size(profile, c.own) : c.pad.size);
            float[] moved = c.own == null ? null : settings.place(c.own.name);
            float[] middle = moved != null ? Layout.middle(new Profile.Place(Profile.Place.FREE, moved[0], moved[1]), c.r, w, h, unit)
                    : Layout.middle(c.own != null ? Layout.place(profile, c.own) : c.pad.at, c.r, w, h, unit);
            c.x = middle[0];
            c.y = middle[1];
        }
        cancelR = Layout.CROSS * unit;
        crossed = null;
        List<Rect> all = new ArrayList<>(Collections.singletonList(new Rect(0, 0, (int) w, (int) h)));
        if (Build.VERSION.SDK_INT >= 29) setSystemGestureExclusionRects(all);
        invalidate();
    }

    // --- Changing them -------------------------------------------------------------------
    /** Null when it is done: then they work again. */
    void edit(Editor editor) {
        letGo(true);
        this.editor = editor;
        picked = null;
        invalidate();
    }
    Item picked() { return picked; }
    void pick(String name) {
        picked = null;
        for (Item item : items) if (item.name().equals(name)) picked = item;
        invalidate();
    }
    /** Where it is now, counted from the nearest corner: there the thumb is on any screen. */
    Profile.Place place(Item item) { return Layout.anchor(item.x, item.y, getWidth(), getHeight(), unit); }

    private boolean shown(Item c) {
        if (c.kind == OPTIONS) return editor == null;
        if (c.pad != null) return editor != null || (settings.showControls && (c.pad.always || settings.pads));
        if (profile.hidden.contains(c.own.name)) return editor == null && c.latched;  // something is in that hand: there has to be a way to let go
        if (c.kind == WALK && settings.room < 2) return false;
        if (c.kind == SHOW_PADS) {
            boolean some = false;
            for (Profile.Pad pad : profile.pads) some |= !pad.always;
            if (!some) return false;
        }
        return editor != null || settings.showControls || c.kind == MODE || c.kind == WALK;
    }

    // --- Drawing -------------------------------------------------------------------------
    private void ring(float x, float y, float r, int inside, int insideAlpha, int around, int aroundAlpha, float width) {
        fill.setColor(inside);
        fill.setAlpha(insideAlpha);
        line.setColor(around);
        line.setAlpha(aroundAlpha);
        line.setStrokeWidth(width * dp);
        onto.drawCircle(x, y, r, fill);
        onto.drawCircle(x, y, r, line);
    }
    private Canvas onto;
    private void words(String what, float x, float y, float size, int color, int alpha) {
        text.setColor(color);
        text.setAlpha(alpha);
        text.setTextSize(size);
        onto.drawText(what, x, y - (text.ascent() + text.descent()) / 2, text);
    }
    // No wider than there is room for.
    private void words(String what, float x, float y, float size, float room, int color, int alpha) {
        text.setTextSize(size);
        float wide = text.measureText(what);
        words(what, x, y, wide > room ? size * room / wide : size, color, alpha);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        onto = canvas;
        int alpha = Math.round(255 * settings.opacity), bright = Math.min(255, alpha + 60);
        for (Item c : items) {
            if (!shown(c)) continue;
            if (c.pad != null) {
                draw(c, alpha, bright);
                continue;
            }
            boolean on = c.pressed || c.latched || (c.kind == SHOW_PADS && settings.pads) || (c.kind == MODE && hands)
                    || (c.kind == WALK && settings.leftStick == PhoneRuntime.STICK_WALKS);
            boolean chosen = editor != null && c == picked;
            ring(c.x, c.y, c.r, on ? Color.WHITE : Color.BLACK, on ? alpha * 6 / 10 : alpha / 3, chosen ? ACCENT : Color.WHITE, chosen ? 255 : alpha, chosen ? 3 : 1.5f);
            if (c.kind == STICK) {
                fill.setColor(Color.WHITE);
                fill.setAlpha(alpha * 7 / 10);
                canvas.drawCircle(c.x + c.dx * c.r * 0.6f, c.y - c.dy * c.r * 0.6f, c.r * 0.42f, fill);
                continue;
            }
            String label = c.kind == MODE && hands ? "Hands" : settings.climbs && grips(c) ? "Grab" : c.label;
            words(label, c.x, c.y, c.r * (label.length() > 2 ? 0.55f : 0.8f), on ? Color.BLACK : Color.WHITE, bright);
        }
        if (editor != null) return;
        if (hands && (settings.finger == Profile.SWINGS || settings.finger == Profile.SPINS)) drawStrokes(alpha / 2);
        boolean aims = settings.crosshair && !hands;
        if (settings.climbs && !hands || aims) {  // where the hands will reach, or what a gun points at
            float x = getWidth() / 2f, y = getHeight() / 2f;
            ring(x, y, aims ? 7 * dp : 4 * dp, Color.BLACK, aims ? 0 : alpha / 2, Color.WHITE, aims ? bright : 0, 1.5f);
            fill.setColor(Color.WHITE);
            fill.setAlpha(bright);
            canvas.drawCircle(x, y, (aims ? 1.5f : 2.5f) * dp, fill);
        }
        if (cancelable() != null) {
            cross();
            ring(cancelX, cancelY, cancelR, cancels ? 0xffc62828 : Color.BLACK, cancels ? 200 : 110, Color.WHITE, 220, 1.5f);
            words("\u2715", cancelX, cancelY, cancelR * 0.8f, Color.WHITE, 230);
        }
    }

    private void draw(Item c, int alpha, int bright) {
        Profile.Pad pad = c.pad;
        boolean on = c.pressed || c.kept || c.run != null && !c.run.done, chosen = editor != null && c == picked;
        ring(c.x, c.y, c.r, on ? ACCENT : Color.BLACK, on ? Math.max(90, alpha * 7 / 10) : alpha * 4 / 10, on || chosen ? ACCENT : Color.WHITE, chosen ? 255 : on ? 230 : alpha, chosen ? 3 : 1.5f);
        String face = pad.icon();
        int ink = on ? 0xff201a08 : Color.WHITE;
        if (face.isEmpty()) words(c.label, c.x, c.y, c.r * (c.label.length() > 2 ? 0.55f : 0.8f), 1.7f * c.r, ink, bright);
        else {
            boolean gestures = pad.swiped();  // these stand around the picture
            words(face, c.x, c.y - c.r * (gestures ? 0.08f : 0.18f), c.r * (gestures ? 0.62f : 0.85f), 1.6f * c.r, ink, bright);
            words(c.label, c.x, c.y + c.r * (gestures ? 0.38f : 0.55f), c.r * (gestures ? 0.24f : 0.36f), (gestures ? 0.95f : 1.55f) * c.r, ink, bright);
        }
        // What a swipe does stands on the side it goes to.
        for (Profile.Gesture gesture : pad.does.keySet()) {
            float sideX = gesture == Profile.Gesture.LEFT ? -1 : gesture == Profile.Gesture.RIGHT ? 1 : 0, sideY = gesture == Profile.Gesture.UP ? -1 : gesture == Profile.Gesture.DOWN ? 1 : 0;
            if (sideX == 0 && sideY == 0) continue;
            Doing doing = pad.does(gesture).shown();
            words(doing == null ? "\u23FA\uFE0F" : doing.face.isEmpty() ? doing.name : doing.face, c.x + sideX * c.r * 0.76f, c.y + sideY * c.r * 0.76f, c.r * 0.27f, ink, bright);
        }
        if (pad.does(Profile.Gesture.SWIPE) != null) for (int i = 0; i < 4; i++) {
            float x = i == 0 ? 1 : i == 1 ? -1 : 0, y = i == 2 ? 1 : i == 3 ? -1 : 0;
            words(i == 0 ? "\u203A" : i == 1 ? "\u2039" : i == 2 ? "\u02C5" : "\u02C4", c.x + x * c.r * 0.8f, c.y + y * c.r * 0.8f, c.r * 0.34f, ink, bright);
        }
        float full = c.pressed && charges(c.run) ? 1000 * PhoneRuntime.charges(PhoneRuntime.move(c.run.doing().move)) : 0;
        if (full > 0) {  // how strong it is by now
            float part = Math.min(1, (SystemClock.uptimeMillis() - c.run.began) / full);
            line.setColor(Color.WHITE);
            line.setAlpha(255);
            line.setStrokeWidth(4 * dp);
            onto.drawArc(c.x - c.r, c.y - c.r, c.x + c.r, c.y + c.r, -90, 360 * part, false, line);
            if (part < 1) postInvalidateOnAnimation();
        }
        if (c.run != null && !c.run.done) postInvalidateDelayed(60);  // its light goes out when it is done
        if (pad.key.isEmpty() || editor == null) return;
        words("\u2328", c.x + c.r * 0.7f, c.y - c.r * 0.7f, c.r * 0.4f, ACCENT, 255);
    }

    // --- Fingers ---------------------------------------------------------------------------
    private Item at(float x, float y) {
        Item best = null;
        float nearest = Float.MAX_VALUE;
        for (Item c : items) {
            if (!shown(c)) continue;
            // A little beyond its edge still counts, and more around a stick: the thumb finds it without a look.
            float d = (float) Math.hypot(x - c.x, y - c.y) - c.r;
            if (d < (c.kind == STICK ? 16 : 8) * dp && d < nearest) {
                nearest = d;
                best = c;
            }
        }
        return best;
    }

    @SuppressLint("ClickableViewAccessibility")
    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int index = event.getActionIndex();
        // Android takes a touch back that was the palm's, or that became a gesture of its own.
        boolean taken = Build.VERSION.SDK_INT >= 33 && (event.getFlags() & MotionEvent.FLAG_CANCELED) != 0;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                requestUnbufferedDispatch(event);  // each move at once, not with the screen's next picture
                // fall through
            case MotionEvent.ACTION_POINTER_DOWN:
                down(event.getPointerId(index), event.getX(index), event.getY(index));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < event.getPointerCount(); i++) {
                    Finger finger = fingers.get(event.getPointerId(i));
                    if (finger != null) move(finger, event.getX(i), event.getY(i));
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int id = event.getPointerId(index);
                Finger finger = fingers.get(id);
                fingers.remove(id);
                if (finger != null) up(finger, event.getX(index), event.getY(index), taken);
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < fingers.size() && editor != null; i++) if (fingers.valueAt(i).item != null && fingers.valueAt(i).moved) editor.moved(fingers.valueAt(i).item);
                letGo(false);
                break;
            default:
                break;
        }
        invalidate();
        return true;
    }

    private float across(float x) { return 2 * x / getWidth() - 1; }
    private float upward(float y) { return 1 - 2 * y / getHeight(); }
    private void click(boolean light) {
        if (!settings.clicks) return;
        performHapticFeedback(light ? HapticFeedbackConstants.CLOCK_TICK : HapticFeedbackConstants.VIRTUAL_KEY);
    }

    private void down(int id, float x, float y) {
        Finger finger = new Finger();
        finger.startX = finger.fromX = finger.x = x;
        finger.startY = finger.fromY = finger.y = y;
        finger.start = SystemClock.uptimeMillis();
        finger.item = at(x, y);
        fingers.put(id, finger);
        Item c = finger.item;
        if (editor != null) {
            picked = c;
            return;
        }
        if (c == null) {
            if (!hands) return;
            int hand = settings.oneHand || oneRemote() ? acts.better() : x < getWidth() / 2f ? 0 : 1;
            for (int i = 0; i < fingers.size(); i++)
                if (fingers.valueAt(i).hand == hand || fingers.valueAt(i).arm == hand) return;  // that hand is held already
            if (settings.climbs) {
                finger.arm = finger.hand = hand;
                body.reach(hand, across(x), upward(y));
                press(grip(hand), true);  // as the Grab button: the hand holds something
                return;
            }
            finger.hand = hand;
            if (settings.finger == Profile.SWINGS || settings.finger == Profile.SPINS) {
                finger.blade = true;
                return;
            }
            // Down again right after letting go: the hand closes too. Blades and guns are held all the while.
            finger.grabs = settings.finger == Profile.MOVES_HAND && finger.start - lifted[hand] < AGAIN_MILLIS;
            if (settings.finger == Profile.SHOOTS) {
                now(eases, hand);  // each touch is a shot of its own
                never(rests, hand);
                wait(finger, AIMED_MILLIS, () -> fire(finger));
            }
            body.hold(hand, across(x), upward(y));
            if (finger.grabs) press(grip(hand), true);
            return;
        }
        if (c.kind == STICK) {
            move(finger, x, y);
            return;
        }
        click(false);
        if (c.kind == PAD) press(c, finger);
        else if (c.kind == MODE) {
            letGo(false);
            fingers.put(id, finger);
            hands = !hands;
        } else if (c.kind == WALK) {
            letGo(false);
            fingers.put(id, finger);
            settings.leftStick = settings.leftStick == PhoneRuntime.STICK_WALKS ? PhoneRuntime.STICK_GAME : PhoneRuntime.STICK_WALKS;
            settings.save();
        } else if (c.kind == SHOW_PADS) {
            settings.pads = !settings.pads;  // what the hands hold stays in them
            settings.save();
        } else if (c.kind >= 0) {
            c.since = finger.start;
            press(c, true);
            if (settings.climbs && grips(c)) {
                finger.arm = c.hand;
                // Where the player looks, a little to the hand's own side.
                body.reach(c.hand, c.hand == 0 ? -0.04f : 0.04f, 0);
            }
        }
    }

    private void move(Finger finger, float x, float y) {
        float dx = x - finger.x, dy = y - finger.y;
        finger.x = x;
        finger.y = y;
        boolean was = finger.moved;
        if (Math.hypot(x - finger.startX, y - finger.startY) > SLOP * dp) finger.moved = true;
        Item c = finger.item;
        if (editor != null) {
            if (c == null || !finger.moved) return;
            if (!was) {  // it does not jump under the finger
                dx = x - finger.startX;
                dy = y - finger.startY;
                editor.moving(c);
            }
            c.x = Math.max(c.r, Math.min(getWidth() - c.r, c.x + dx));
            c.y = Math.max(c.r, Math.min(getHeight() - c.r, c.y + dy));
            return;
        }
        if (finger.arm >= 0) pull(finger.arm, dx, dy);
        else if (c != null && c.kind == STICK) {
            float tiltX = (x - c.x) / c.r, tiltY = (c.y - y) / c.r;
            float length = (float) Math.hypot(tiltX, tiltY);
            if (length > 1) {
                tiltX /= length;
                tiltY /= length;
            } else if (length < 0.12f) {
                tiltX = tiltY = 0;
            }
            c.pressed = true;
            c.dx = tiltX;
            c.dy = tiltY;
            if (c.hand == 0 && steers()) steer(tiltX, tiltY);
            else body.stick(c.hand, tiltX, tiltY);
        } else if (finger.blade) draw(finger);
        else if (finger.hand >= 0) body.hold(finger.hand, across(x), upward(y));
        else if (c != null && c.kind == PAD) drag(c, finger, dx, dy);
        else if (finger.moved && !finger.idle) look(dx, dy);  // also from a trigger or a grip: one thumb aims and fires
    }

    // --- Blades that strokes swing, and guns that a touch fires -----------------------------------
    private static final long AIMED_MILLIS = 45, SHOT_MILLIS = 70, SHOWN_MILLIS = 350, SONG_MILLIS = 3000;
    private static final float STROKE = 16, LANE = 82, REST_IN = 201;  // dp: 13 mm are one lane; the thumb rests 32 mm from the edge
    private final float[][] drawn = new float[2][5];              // each hand's last stroke, and when
    // What is still to come when a finger is gone: the trigger is let go, and the gun goes back to its rest.
    private final Runnable[] eases = new Runnable[2], rests = new Runnable[2];
    private void later(Runnable[] which, int hand, long millis, Runnable what) {
        which[hand] = () -> {
            which[hand] = null;
            what.run();
        };
        postDelayed(which[hand], millis);
    }
    private void now(Runnable[] which, int hand) {
        Runnable what = which[hand];
        never(which, hand);
        if (what != null) what.run();
    }
    private void never(Runnable[] which, int hand) {
        if (which[hand] != null) removeCallbacks(which[hand]);
        which[hand] = null;
    }

    private void wait(Finger finger, long millis, Runnable then) {
        finger.waits = () -> {
            finger.waits = null;
            then.run();
            invalidate();
        };
        postDelayed(finger.waits, millis);
    }

    // The direction counts, and the line: the thumb's resting place is between the hand's own two lanes.
    private void draw(Finger finger) {
        float right = finger.x - finger.fromX, up = finger.fromY - finger.y, far = (float) Math.hypot(right, up);
        // Going on the same way, the next one is measured from where the finger turns.
        if (finger.strokes && right * finger.wayX + up * finger.wayY >= 0.34f * far) {
            finger.fromX = finger.x;
            finger.fromY = finger.y;
        } else if (far >= STROKE * dp) {
            swiped = SystemClock.uptimeMillis();
            swing(finger, right / far, up / far);
        }
    }
    // Who swiped a moment ago is in the middle of a song: there a tap cuts. In a game's menus it clicks.
    private boolean plays() { return swiped != 0 && SystemClock.uptimeMillis() - swiped < SONG_MILLIS; }
    private long swiped;
    private float restX(int hand) { return hand == 0 ? Math.min(REST_IN * dp, getWidth() / 4f) : getWidth() - Math.min(REST_IN * dp, getWidth() / 4f); }
    private void swing(Finger finger, float right, float up) {
        forget(finger);
        float x = (finger.hand == 0 ? -0.6f : 0.6f) + (finger.fromX - restX(finger.hand)) / (LANE * dp) * 0.6f, y = 1.33f - (finger.fromY - getHeight() / 2f) / (LANE * dp) * 0.55f;
        body.stroke(finger.hand, x + 0.3f * right, y + 0.3f * up, right, up);
        click(true);
        drawn[finger.hand] = new float[] {finger.fromX, finger.fromY, finger.fromX + right * 60 * dp, finger.fromY - up * 60 * dp, SystemClock.uptimeMillis() % 1_000_000};
        stroke(finger, right, up);
    }
    private void drawStrokes(int alpha) {
        for (int hand = 0; hand < 2; hand++) {
            fill.setColor(hand == 0 ? 0xffff8a80 : 0xff9dc0ff);
            fill.setAlpha(alpha);
            for (int lane = -1; lane < 2; lane += 2) for (int row = -1; row < 2; row++)
                onto.drawCircle(restX(hand) + lane * LANE / 2 * dp, getHeight() / 2f + row * LANE * dp, 3 * dp, fill);
            float[] last = drawn[hand];
            float gone = (SystemClock.uptimeMillis() % 1_000_000 - last[4]) / SHOWN_MILLIS;
            if (last[4] == 0 || gone < 0 || gone > 1) continue;
            line.setColor(hand == 0 ? 0xffff8a80 : 0xff9dc0ff);
            line.setAlpha(Math.round(255 * (1 - gone)));
            line.setStrokeWidth(5 * dp);
            onto.drawLine(last[0], last[1], last[2], last[3], line);
            postInvalidateOnAnimation();
        }
    }

    private void fire(Finger finger) {
        finger.fired = SystemClock.uptimeMillis();
        body.press(finger.hand == 0 ? PhoneRuntime.LEFT_TRIGGER : PhoneRuntime.RIGHT_TRIGGER, true);
    }
    // The shot lasts long enough for a slow game to see it, and the gun stays on its target until then.
    private void ceaseFire(Finger finger, boolean taken) {
        int hand = finger.hand;
        forget(finger);
        if (finger.fired == 0 && !taken) fire(finger);
        long still = finger.fired == 0 ? 0 : Math.max(0, finger.fired + SHOT_MILLIS - SystemClock.uptimeMillis());
        if (finger.fired != 0) later(eases, hand, still, () -> body.press(hand == 0 ? PhoneRuntime.LEFT_TRIGGER : PhoneRuntime.RIGHT_TRIGGER, false));
        later(rests, hand, still + SHOT_MILLIS, () -> body.release(hand));
    }

    private boolean steers() { return acts.does("wheel") || acts.does("flight"); }
    // The thumb and the phone's tilt add up.
    private void steer(float x, float y) {
        steerX = x;
        steerY = y;
        body.guide(Math.max(-1, Math.min(1, steerX + tilted)), steerY);
    }

    private void look(float dx, float dy) {
        // Across the whole screen: about the width of what it shows.
        float turn = (float) Math.toRadians(settings.fov) / getHeight() * 1.6f * settings.lookSpeed * (acts.does("aim") ? settings.slow : 1);
        body.look(-dx * turn, -dy * turn);
    }
    private void pull(int hand, float dx, float dy) {
        // A third of the screen's height is a whole arm's length.
        float metres = 3 * settings.pull / getHeight();
        body.pull(hand, dx * metres, -dy * metres);
    }

    private void up(Finger finger, float x, float y, boolean taken) {
        long now = SystemClock.uptimeMillis();
        Item c = finger.item;
        if (finger.arm >= 0) body.let(finger.arm);
        if (editor != null) {
            if (c != null && finger.moved) editor.moved(c);
            else if (!finger.moved && !taken) editor.tapped(c);
            return;
        }
        if (c == null) {
            if (finger.arm >= 0) {
                press(grip(finger.arm), false);
                lifted[finger.arm] = 0;
            } else if (finger.hand >= 0) {
                boolean clicks = !taken && !finger.moved && now - finger.start < TAP_MILLIS;
                forget(finger);
                if (settings.finger == Profile.SHOOTS) {
                    ceaseFire(finger, taken);
                    return;
                }
                if (finger.blade && clicks && plays()) {
                    clicks = false;
                    if (!finger.strokes) swing(finger, 0, -1);
                }
                if (finger.blade) body.restBlade(finger.hand);
                else body.release(finger.hand);
                if (finger.grabs) press(grip(finger.hand), false);
                lifted[finger.hand] = now;
                // Who swings blades points and clicks with a tap.
                if (settings.finger != Profile.MOVES_HAND && clicks) body.tap(across(x), upward(y));
            } else if (!hands && !taken && !finger.moved && now - finger.start < TAP_MILLIS) {
                int aims = acts.hand("aim");
                if (aims >= 0) acts.tap(Profile.Action.read((aims == 0 ? "lt " : "rt ") + 90));
                else if (settings.climbs) body.poke(across(x), upward(y));
                else body.tap(across(x), upward(y));
            }
        } else if (c.kind == STICK) {
            c.pressed = false;
            c.dx = c.dy = 0;
            if (c.hand == 0 && steers()) steer(0, 0);
            body.stick(c.hand, 0, 0);
        } else if (c.kind == OPTIONS) {
            if (!taken) host.openMenu();
        } else if (c.kind == PAD) {
            lift(c, finger, taken);
        } else if (c.kind >= 0) {
            if (taken || c.touches > 1) {  // what a tap had put into the hand stays in it; and the last finger decides
                press(c, false);
                return;
            }
            boolean grip = grips(c) && !settings.climbs;
            // A short press of a grip keeps the hand closed until the next.
            boolean latch = grip && settings.latchGrips && now - c.since < LATCH_MILLIS && !c.latched && !finger.moved;
            if (c.latched) body.press(c.kind, false);
            c.latched = latch;
            if (latch) body.press(c.kind, true);
            press(c, false);
        }
    }

    // --- A button of the player's ------------------------------------------------------------
    private static final Profile.Gesture TAP = Profile.Gesture.TAP, HOLD = Profile.Gesture.HOLD, SWIPED = Profile.Gesture.SWIPE;
    // A button that only slashes slashes where it is swiped, too. And what a tap does goes on while the button is held, if it can.
    private static Profile.Action does(Profile.Pad pad, Profile.Gesture gesture) {
        Profile.Action action = pad.does(gesture), tap = pad.does(TAP);
        if (action != null || tap == null) return action;
        return gesture == SWIPED && slashes(pad) || gesture == HOLD && tap.lasts() ? tap : null;
    }
    private static boolean slashes(Profile.Pad pad) { return pad.simple() && pad.does(TAP).single() && pad.does(TAP).first() != null && pad.does(TAP).first().id.equals("slash"); }
    private static boolean atOnce(Profile.Pad pad) { return pad.simple() && !slashes(pad); }

    private void press(Item c, Finger finger) {
        finger.idle = c.pressed;  // another finger is on it
        if (finger.idle) return;
        c.pressed = true;
        c.since = finger.start;
        if (c.kept) {
            finger.ends = true;
            return;
        }
        c.run = null;  // what the last tap began ends by itself
        if (atOnce(c.pad)) {
            c.run = acts.begin(does(c.pad, TAP));
            return;
        }
        if (does(c.pad, HOLD) == null) return;
        finger.waits = () -> {
            finger.waits = null;
            if (finger.strokes || finger.moved || !c.pressed) return;
            click(true);
            c.run = acts.begin(does(c.pad, HOLD));
            invalidate();
        };
        postDelayed(finger.waits, HOLD_MILLIS);
    }

    // Which of its swipes that is: the one it goes to most, or the next best that the button knows.
    private static Profile.Gesture way(Profile.Pad pad, float right, float up) {
        Profile.Gesture across = right < 0 ? Profile.Gesture.LEFT : Profile.Gesture.RIGHT, upright = up < 0 ? Profile.Gesture.DOWN : Profile.Gesture.UP;
        boolean flat = Math.abs(right) > Math.abs(up);
        Profile.Gesture first = flat ? across : upright, second = flat ? upright : across;
        if (does(pad, first) != null) return first;
        if (does(pad, SWIPED) != null) return SWIPED;
        float most = Math.max(Math.abs(right), Math.abs(up)), other = Math.min(Math.abs(right), Math.abs(up));
        return does(pad, second) != null && other > 0.4f * most ? second : null;
    }

    private void drag(Item c, Finger finger, float dx, float dy) {
        if (finger.idle || finger.ends) return;
        // What is drawn back waits for the finger to go, or to slide onto the cross.
        boolean drawn = charges(c.run), lasts = c.run != null && !c.run.done && (!finger.strokes || drawn);
        Doing doing = c.run == null ? null : c.run.doing();
        if (drawn) {
            cross();
            cancels = Math.hypot(finger.x - cancelX, finger.y - cancelY) < cancelR * 1.2f;
            if (cancels) return;
        }
        if (!atOnce(c.pad)) {
            float right = finger.x - finger.fromX, up = finger.fromY - finger.y, far = (float) Math.hypot(right, up);
            if (lasts && doing != null && doing.id.equals("slash")) {  // a raised blade comes down that way
                if (far < SWIPE * dp) return;
                click(true);
                c.run.end(right, up);
                stroke(finger, right / far, up / far);
                return;
            }
            if (!lasts) {
                // Going on the same way, the next swipe is measured from where the finger turns.
                boolean goesOn = finger.strokes && right * finger.wayX + up * finger.wayY > 0;
                if (goesOn) {
                    finger.fromX = finger.x;
                    finger.fromY = finger.y;
                    return;
                }
                if (far < (finger.strokes ? TURN_BACK : SWIPE) * dp) return;
                Profile.Gesture gesture = way(c.pad, right, up);
                stroke(finger, right / far, up / far);
                if (gesture == null) return;
                forget(finger);
                if (c.run != null && !c.run.done) c.run.end(0, 0);
                click(true);
                c.run = acts.swipe(does(c.pad, gesture), right, up);
                return;
            }
        }
        if (!finger.moved) return;
        if (doing == null) look(dx, dy);
        else if (doing.kind == Doing.Kind.REACH) pull(c.run.hand(), dx, dy);
        else if (doing.kind == Doing.Kind.WRIST) {
            // Also for phones that do not feel themselves turn: across like a key, up and down.
            float turn = 2.5f * settings.wristSpeed / getHeight();
            body.turn(c.run.hand(), -dy * turn, 0, -dx * turn);
        } else if (doing.id.equals("wheel") || doing.id.equals("flight")) steer(within((finger.x - finger.startX) / (90 * dp)), within((finger.startY - finger.y) / (90 * dp)));
        else look(dx, dy);
    }
    private static float within(float part) { return Math.max(-1, Math.min(1, part)); }
    private static void stroke(Finger finger, float wayX, float wayY) {
        finger.strokes = true;
        finger.wayX = wayX;
        finger.wayY = wayY;
        finger.fromX = finger.x;
        finger.fromY = finger.y;
    }
    private void forget(Finger finger) {
        if (finger.waits != null) removeCallbacks(finger.waits);
        finger.waits = null;
    }

    private void lift(Item c, Finger finger, boolean taken) {
        if (finger.idle) return;
        forget(finger);
        boolean cancelled = cancels && cancelable() == c || taken;
        cancels = false;
        c.pressed = false;
        if (finger.ends) {
            if (!taken) end(c, false);
            return;
        }
        if (c.run == null && !finger.strokes) {
            if (!taken && does(c.pad, TAP) != null) {
                c.run = acts.begin(does(c.pad, TAP));
                if (c.pad.stays && c.run.action.lasts()) c.kept = true;
                else c.run.end(0, 0);
            }
            return;
        }
        if (c.run == null) return;
        // A short tap keeps it going until the next one.
        if (c.pad.stays && atOnce(c.pad) && c.run.action.lasts() && !c.run.done && !cancelled && SystemClock.uptimeMillis() - c.since < LATCH_MILLIS) {
            c.kept = true;
            return;
        }
        end(c, cancelled);
    }
    private void end(Item c, boolean cancelled) {
        Acts.Run run = c.run;
        c.kept = false;
        c.run = null;
        if (run == null) return;
        boolean steered = run.doing() != null && (run.doing().id.equals("wheel") || run.doing().id.equals("flight"));
        if (cancelled) run.cancel();
        else run.end(0, 0);
        if (steered) {
            tilted = 0;
            steer(0, 0);
        }
    }

    // What is drawn back can be taken back.
    private static boolean charges(Acts.Run run) {
        Doing doing = run == null || run.done ? null : run.doing();
        return doing != null && doing.charges();
    }
    // Where the thumb gets to from the button that is pressed, but not by aiming.
    private void cross() {
        Item c = cancelable();
        if (c == null || c == crossed) return;
        crossed = c;
        List<float[]> others = new ArrayList<>();
        for (Item one : items) if (one != c && shown(one)) others.add(new float[] {one.x, one.y, one.r});
        float[] at = Layout.cross(c.x, c.y, others, getWidth(), getHeight(), unit);
        cancelX = at[0];
        cancelY = at[1];
    }
    private Item cancelable() {
        for (Item c : items) if (c.pad != null && c.pressed && charges(c.run)) return c;
        return null;
    }

    /** A key of the phone or of a gamepad that one of the buttons goes by, too (Profile.KEYS). */
    boolean key(String key, boolean down) {
        if (editor != null) return false;
        if (down) {
            if (keyed.containsKey(key)) return true;
            for (Item c : items) if (c.pad != null && c.pad.key.equals(key)) {
                keyed.put(key, c);
                Finger finger = new Finger();
                finger.start = SystemClock.uptimeMillis();
                press(c, finger);
                pressing.put(key, finger);
                invalidate();
                return true;
            }
            return false;
        }
        Item c = keyed.remove(key);
        Finger finger = pressing.remove(key);
        if (c == null || finger == null) return false;
        lift(c, finger, false);
        invalidate();
        return true;
    }
    private final Map<String, Finger> pressing = new HashMap<>();
    boolean hasKey(String key) {
        for (Profile.Pad pad : profile.pads) if (pad.key.equals(key)) return true;
        return false;
    }

    /** The phone is tilted to a side by this much, in radians: steers a wheel that is held, or leans. */
    void tilted(float roll) {
        if (editor != null) return;
        if (steers()) {
            tilted = settings.tilt ? soft(roll, 0.05f, 0.75f) : 0;
            steer(steerX, steerY);
        } else if (settings.tilt) PhoneRuntime.lean(soft(roll, 0.12f, 0.5f));
    }
    // Nothing near the middle, all of it at the end.
    private static float soft(float value, float from, float to) { return Math.signum(value) * Math.max(0, Math.min(1, (Math.abs(value) - from) / (to - from))); }
    boolean feelsTilt() { return settings.tilt; }

    // --- The hands ---------------------------------------------------------------------------
    /** The hand whose wrist the phone's own turning moves now, or -1. */
    int wrist() { return wrist; }
    /** Whether one of the buttons turns the wrist: that begins with the phone's next move. */
    boolean hasWrist() {
        for (Profile.Pad pad : profile.pads) for (Profile.Action action : pad.does.values()) for (Profile.Step step : action.steps)
            if (step.doing != null && step.doing.kind == Doing.Kind.WRIST) return true;
        return false;
    }
    boolean aims() { return acts.does("aim"); }

    @Override public void wrist(int hand) { wrist = hand; }
    @Override public boolean holds(int hand) {
        Item c = grip(hand);
        return c.pressed || c.latched;
    }
    @Override public void close(int hand, boolean closed) {
        Item c = grip(hand);
        if (c.latched == closed) return;
        c.latched = closed;
        body.press(c.kind, closed);
        invalidate();
    }
    @Override public boolean leftHanded() { return settings.leftHanded; }
    // Gear VR and Oculus Go: the game sees only what is in the right hand (vrapi.cpp).
    @Override public boolean oneRemote() { return settings.hands == 2; }
    @Override public float turnStep() { return 45; }

    private static boolean grips(Item c) { return c.kind == PhoneRuntime.LEFT_GRIP || c.kind == PhoneRuntime.RIGHT_GRIP; }
    private Item grip(int hand) {
        for (Item c : items) if (c.kind == Acts.grip(hand)) return c;
        throw new IllegalStateException();
    }
    private void press(Item c, boolean on) {
        c.touches = Math.max(0, c.touches + (on ? 1 : -1));
        if (c.pressed == on || c.touches > (on ? 1 : 0)) return;  // another finger is on it, too
        c.pressed = on;
        if (on && c.latched && settings.climbs) {
            c.latched = false;
            body.press(c.kind, false);
        }
        body.press(c.kind, on);
    }

    /** The game has the screen again: the hands hold what they held. */
    void back() {
        for (int hand = 0; hand < 2; hand++) if (grip(hand).latched) {
            body.press(Acts.grip(hand), false);
            body.press(Acts.grip(hand), true);
        }
    }

    /** Lets go of all buttons, as when the game leaves the screen. What a tap put into a hand stays there: a menu must not
     *  drop the player's gun. Who crouches stays down, unless it is `all`. */
    void letGo(boolean all) {
        for (int i = 0; i < fingers.size(); i++) forget(fingers.valueAt(i));
        fingers.clear();
        keyed.clear();
        pressing.clear();
        List<Acts.Run> down = new ArrayList<>();
        for (Item c : items) {
            Doing doing = c.kept && c.run != null ? c.run.doing() : null;
            if (!all && doing != null && (doing.id.equals("crouch") || doing.id.equals("lie"))) down.add(c.run);
            else {
                c.kept = false;
                if (c.run != null) c.run.cancel();
                c.run = null;
            }
            c.pressed = false;
            c.touches = 0;
            c.dx = c.dy = 0;
        }
        acts.stop(down);
        Set<Integer> held = new HashSet<>();
        for (int hand = 0; hand < 2; hand++) {
            never(eases, hand);
            never(rests, hand);
            if (grip(hand).latched) held.add(Acts.grip(hand));
        }
        body.letGo(held);
        wrist = -1;
        cancels = false;
        steerX = steerY = tilted = 0;
        invalidate();
    }
}
