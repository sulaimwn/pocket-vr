// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.SystemClock;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * The touch controls over the game: a controller's sticks and buttons, and the
 * rest of the screen. There a drag turns the head and a tap points the right
 * hand and pulls its trigger; with the hands chosen, each half of the screen
 * holds its hand where the finger is. Buttons for moves of the whole arm (throw,
 * slash and so on) and for the wrist come with one more.
 */
@SuppressLint("ViewConstructor")
final class PhoneControls extends View {
    interface Host {
        void openMenu();
    }

    private static final int STICK = -1, MODE = -2, OPTIONS = -3, WALK = -4, SHOW_MOVES = -5, WRIST = -6;
    private static final int MOVE = -20;  // and PhoneRuntime's number of the move
    /** The buttons that come with "Moves": the moves in PhoneRuntime's order, then the wrist. */
    static final String[] MOVES = {"Throw", "Slash", "Punch", "Block", "Bow", "Wrist"};
    private static final long FULL_THROW_MILLIS = 700;  // rig.cpp's kFullThrow
    private static final long TAP_MILLIS = 220, LATCH_MILLIS = 250, AGAIN_MILLIS = 300;

    private static final class Control {
        final String name, label;
        final int kind;       // a PhoneRuntime button, or one of the above
        final int hand;
        final float radius;   // dp
        final float homeX, homeY;  // dp from the nearer side and from the bottom; a negative y is from the top
        final boolean right, middle;
        float x, y, r;        // pixels
        float dx, dy;         // a stick's tilt
        boolean pressed, latched;
        long since;

        Control(String name, String label, int kind, int hand, float radius, String side, float homeX, float homeY) {
            this.name = name;
            this.label = label;
            this.kind = kind;
            this.hand = hand;
            this.radius = radius;
            this.homeX = homeX;
            this.homeY = homeY;
            right = side.equals("right");
            middle = side.equals("middle");
        }
    }

    // What one finger does.
    private static final class Finger {
        Control control;
        float startX, startY, x, y;
        long start;
        boolean moved, grabs;
        int hand = -1;  // the hand it holds
        int arm = -1;   // the arm it reaches and pulls with
        boolean done;   // its slash is on the way, or another finger had the button first
    }

    private final Control[] controls = {
        new Control("leftStick", "", STICK, 0, 58, "left", 96, 92),
        new Control("rightStick", "", STICK, 1, 46, "right", 214, 70),
        new Control("leftTrigger", "LT", PhoneRuntime.LEFT_TRIGGER, 0, 31, "left", 58, 250),
        new Control("leftGrip", "LG", PhoneRuntime.LEFT_GRIP, 0, 31, "left", 132, 236),
        new Control("rightTrigger", "RT", PhoneRuntime.RIGHT_TRIGGER, 1, 36, "right", 60, 222),
        new Control("rightGrip", "RG", PhoneRuntime.RIGHT_GRIP, 1, 31, "right", 140, 214),
        new Control("a", "A", PhoneRuntime.A, 1, 27, "right", 106, 62),
        new Control("b", "B", PhoneRuntime.B, 1, 27, "right", 50, 118),
        new Control("x", "X", PhoneRuntime.X, 0, 24, "left", 206, 58),
        new Control("y", "Y", PhoneRuntime.Y, 0, 24, "left", 206, 118),
        new Control("leftClick", "L3", PhoneRuntime.LEFT_STICK, 0, 18, "left", 206, 168),
        new Control("rightClick", "R3", PhoneRuntime.RIGHT_STICK, 1, 18, "right", 214, 140),
        new Control("menu", "\u2261", PhoneRuntime.MENU, 0, 20, "middle", 92, -36),
        new Control("walk", "Walk", WALK, 0, 24, "middle", -100, -36),  // only in a room (mixed reality)
        new Control("mode", "Look", MODE, 0, 24, "middle", -34, -36),
        new Control("options", "\u2699", OPTIONS, 0, 20, "middle", 34, -36),
        new Control("moves", "Moves", SHOW_MOVES, 0, 24, "middle", 152, -36),
        new Control("throw", MOVES[0], MOVE + PhoneRuntime.THROW, 1, 26, "right", 290, 92),
        new Control("slash", MOVES[1], MOVE + PhoneRuntime.SLASH, 1, 26, "right", 280, 156),
        new Control("punch", MOVES[2], MOVE + PhoneRuntime.PUNCH, 1, 26, "right", 214, 194),
        new Control("block", MOVES[3], MOVE + PhoneRuntime.BLOCK, 0, 26, "left", 268, 88),
        new Control("bow", MOVES[4], MOVE + PhoneRuntime.BOW, 0, 26, "left", 268, 150),
        new Control("wrist", MOVES[5], WRIST, 0, 26, "left", 206, 220),
    };

    private final PhoneSettings settings;
    private final Host host;
    private final float dp;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final SparseArray<Finger> fingers = new SparseArray<>();
    private final long[] lifted = new long[2];
    private boolean hands, editing;
    private int wrist = -1, lastPunch = -1;

    PhoneControls(Context context, PhoneSettings settings, Host host) {
        super(context);
        this.settings = settings;
        this.host = host;
        dp = context.getResources().getDisplayMetrics().density;
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeWidth(1.5f * dp);
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
    }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        layoutControls();
    }

    void layoutControls() {
        float w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        // A narrow screen shrinks the whole pad rather than overlap its halves.
        float unit = dp * Math.min(1, Math.min(w / (640 * dp), h / (320 * dp))) * settings.scale;
        unit = Math.min(unit, Math.min(w / 620, h / 312));  // however large the player wants them
        for (Control c : controls) {
            c.r = c.radius * unit;
            float[] moved = settings.place(c.name);
            if (moved != null) {
                c.x = moved[0] * w;
                c.y = moved[1] * h;
            } else {
                c.x = c.middle ? w / 2 + c.homeX * unit : c.right ? w - c.homeX * unit : c.homeX * unit;
                c.y = c.homeY < 0 ? -c.homeY * unit : h - c.homeY * unit;
            }
            c.x = Math.max(c.r, Math.min(w - c.r, c.x));
            c.y = Math.max(c.r, Math.min(h - c.r, c.y));
        }
        List<Rect> all = new ArrayList<>(Collections.singletonList(new Rect(0, 0, (int) w, (int) h)));
        if (android.os.Build.VERSION.SDK_INT >= 29) setSystemGestureExclusionRects(all);
        invalidate();
    }

    void setEditing(boolean on) {
        letGo();
        editing = on;
        invalidate();
    }

    private boolean shown(Control c) {
        if (c.kind == WALK && !settings.room) return false;
        int move = c.kind == WRIST ? MOVES.length - 1 : c.kind >= MOVE && c.kind < MOVE + MOVES.length - 1 ? c.kind - MOVE : -1;
        if (move >= 0 && (!settings.moves || (settings.hiddenMoves & 1 << move) != 0)) return false;
        return editing || settings.showControls || c.kind == OPTIONS || c.kind == MODE || c.kind == WALK;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int alpha = Math.round(255 * settings.opacity);
        for (Control c : controls) {
            if (!shown(c)) continue;
            boolean on = c.pressed || c.latched || (c.kind == SHOW_MOVES && settings.moves) || (c.kind == MODE && hands) || (c.kind == WALK && settings.leftStick == PhoneRuntime.STICK_WALKS);
            fill.setColor(on ? Color.WHITE : Color.BLACK);
            fill.setAlpha(on ? alpha * 6 / 10 : alpha / 3);
            line.setColor(editing ? Color.YELLOW : Color.WHITE);
            line.setAlpha(alpha);
            canvas.drawCircle(c.x, c.y, c.r, fill);
            canvas.drawCircle(c.x, c.y, c.r, line);
            if (c.kind == STICK) {
                fill.setColor(Color.WHITE);
                fill.setAlpha(alpha * 7 / 10);
                canvas.drawCircle(c.x + c.dx * c.r * 0.6f, c.y - c.dy * c.r * 0.6f, c.r * 0.42f, fill);
                continue;
            }
            if (c.kind == MOVE + PhoneRuntime.THROW && c.pressed) {  // how strong it is by now
                float part = Math.min(1, (float) (SystemClock.uptimeMillis() - c.since) / FULL_THROW_MILLIS);
                line.setAlpha(255);
                line.setStrokeWidth(4 * dp);
                canvas.drawArc(c.x - c.r, c.y - c.r, c.x + c.r, c.y + c.r, -90, 360 * part, false, line);
                line.setStrokeWidth(1.5f * dp);
                if (part < 1) postInvalidateOnAnimation();
            }
            text.setColor(on ? Color.BLACK : Color.WHITE);
            text.setAlpha(Math.min(255, alpha + 60));
            String label = c.kind == MODE && hands ? "Hands" : settings.climbs && grips(c) ? "Grab" : c.label;
            text.setTextSize(c.r * (label.length() > 2 ? 0.55f : 0.8f));
            canvas.drawText(label, c.x, c.y - (text.ascent() + text.descent()) / 2, text);
        }
        if (settings.climbs && !hands && !editing) {  // where the hands will reach
            fill.setColor(Color.BLACK);
            fill.setAlpha(alpha / 2);
            canvas.drawCircle(getWidth() / 2f, getHeight() / 2f, 4 * dp, fill);
            fill.setColor(Color.WHITE);
            fill.setAlpha(Math.min(255, alpha + 60));
            canvas.drawCircle(getWidth() / 2f, getHeight() / 2f, 2.5f * dp, fill);
        }
        if (editing) {
            text.setColor(Color.YELLOW);
            text.setTextSize(16 * dp);
            canvas.drawText("Drag the controls into place, then tap \u2699", getWidth() / 2f, getHeight() / 2f, text);
        }
    }

    private Control at(float x, float y) {
        Control best = null;
        float nearest = Float.MAX_VALUE;
        for (Control c : controls) {
            if (!shown(c)) continue;
            // A little beyond its edge still counts.
            float d = (float) Math.hypot(x - c.x, y - c.y) - c.r;
            if (d < 8 * dp && d < nearest) {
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
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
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
                if (finger != null) up(finger, event.getX(index), event.getY(index));
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                letGo();
                break;
            default:
                break;
        }
        invalidate();
        return true;
    }

    private float across(float x) {
        return 2 * x / getWidth() - 1;
    }

    private float upward(float y) {
        return 1 - 2 * y / getHeight();
    }

    private void down(int id, float x, float y) {
        Finger finger = new Finger();
        finger.startX = finger.x = x;
        finger.startY = finger.y = y;
        finger.start = SystemClock.uptimeMillis();
        finger.control = at(x, y);
        fingers.put(id, finger);
        Control c = finger.control;
        if (editing) return;
        if (c == null) {
            if (!hands) return;
            int hand = x < getWidth() / 2f ? 0 : 1;
            for (int i = 0; i < fingers.size(); i++)
                if (fingers.valueAt(i).hand == hand) return;  // that hand is held already
            if (settings.climbs) {
                finger.arm = finger.hand = hand;
                PhoneRuntime.reach(hand, across(x), upward(y));
                press(grip(hand), true);  // as the Grab button: the hand holds something
                return;
            }
            finger.hand = hand;
            // Down again right after letting go: the hand closes too.
            finger.grabs = finger.start - lifted[hand] < AGAIN_MILLIS;
            PhoneRuntime.hold(hand, across(x), upward(y));
            if (finger.grabs) press(grip(hand), true);
        } else if (c.kind == STICK) {
            move(finger, x, y);
        } else if (c.kind == MODE) {
            letGo();
            fingers.put(id, finger);
            hands = !hands;
        } else if (c.kind == WALK) {
            letGo();
            fingers.put(id, finger);
            settings.leftStick = settings.leftStick == PhoneRuntime.STICK_WALKS ? PhoneRuntime.STICK_GAME : PhoneRuntime.STICK_WALKS;
            settings.save();
        } else if (c.kind == SHOW_MOVES) {
            settings.moves = !settings.moves;  // what the hands hold stays in them
            settings.save();
        } else if (c.kind == WRIST) {
            finger.done = c.pressed;  // another finger is on it
            if (finger.done) return;
            c.pressed = true;
            wrist = mainHand();
        } else if (c.kind <= MOVE + PhoneRuntime.BOW && c.kind >= MOVE) {
            finger.done = c.pressed;
            if (finger.done) return;
            c.pressed = true;
            c.since = finger.start;
            int move = c.kind - MOVE, hand = mainHand();
            // Punches come from both hands in turn. With something in one of them, that one stabs.
            if (move == PhoneRuntime.PUNCH && !oneRemote() && holds(0) == holds(1)) hand = lastPunch < 0 ? hand : 1 - lastPunch;
            if (move == PhoneRuntime.PUNCH) lastPunch = hand;
            // What one hand holds then is the bow: the other draws.
            if (move == PhoneRuntime.BOW && !oneRemote() && holds(0) != holds(1)) hand = 1 - hand;
            // Some games hold with the trigger.
            boolean left = trigger(PhoneRuntime.LEFT_TRIGGER), right = trigger(PhoneRuntime.RIGHT_TRIGGER);
            if (move == PhoneRuntime.THROW && !oneRemote() && !holds(0) && !holds(1) && left != right) hand = left ? 0 : 1;
            PhoneRuntime.begin(move, hand);
        } else if (c.kind >= 0) {
            c.since = finger.start;
            c.pressed = true;
            PhoneRuntime.button(PhoneRuntime.TOUCH, c.kind, 1);
            if (settings.climbs && grips(c)) {
                finger.arm = c.hand;
                // Where the player looks, a little to the hand's own side.
                PhoneRuntime.reach(c.hand, c.hand == 0 ? -0.04f : 0.04f, 0);
            }
        }
    }

    /** The hand whose wrist the phone's own turning moves now, or -1. */
    int wrist() { return wrist; }

    private boolean holds(int hand) {
        Control c = grip(hand);
        return c.pressed || c.latched;
    }

    private boolean trigger(int kind) {
        for (Control c : controls) if (c.kind == kind) return c.pressed;
        return false;
    }

    // Gear VR and Oculus Go: the game sees only what is in the right hand (vrapi.cpp).
    private boolean oneRemote() { return settings.hands == 2; }

    // The one that holds something, or the player's better one.
    private int mainHand() {
        if (oneRemote()) return 1;
        return holds(0) != holds(1) ? holds(0) ? 0 : 1 : settings.leftHanded ? 0 : 1;
    }

    // What a hand held by a tap on its grip is let go in the move (rig.cpp), not by the next tap.
    private void unlatch(int hand) {
        Control c = grip(hand);
        if (!c.latched) return;
        c.latched = false;
        PhoneRuntime.button(PhoneRuntime.TOUCH, c.kind, 0);
    }

    // The player lets go of a move's button, or swiped it: (x, y) is the way, y up.
    private void finish(Control c, float x, float y) {
        int move = c.kind - MOVE;
        c.pressed = false;
        int opens = PhoneRuntime.end(move, x, y);
        for (int hand = 0; hand < 2; hand++) if ((opens & 1 << hand) != 0) unlatch(hand);
    }

    private static boolean grips(Control c) { return c.kind == PhoneRuntime.LEFT_GRIP || c.kind == PhoneRuntime.RIGHT_GRIP; }

    private void move(Finger finger, float x, float y) {
        float dx = x - finger.x, dy = y - finger.y;
        finger.x = x;
        finger.y = y;
        if (Math.hypot(x - finger.startX, y - finger.startY) > 10 * dp) finger.moved = true;
        Control c = finger.control;
        if (editing) {
            if (c != null && finger.moved) {
                c.x = Math.max(c.r, Math.min(getWidth() - c.r, x));
                c.y = Math.max(c.r, Math.min(getHeight() - c.r, y));
            }
            return;
        }
        if (finger.arm >= 0) {
            // A third of the screen's height is a whole arm's length.
            float metres = 3 * settings.pull / getHeight();
            PhoneRuntime.pull(finger.arm, dx * metres, -dy * metres);
        } else if (c != null && c.kind == STICK) {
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
            PhoneRuntime.stick(PhoneRuntime.TOUCH, c.hand, tiltX, tiltY);
        } else if (finger.hand >= 0) {
            PhoneRuntime.hold(finger.hand, across(x), upward(y));
        } else if (c != null && c.kind == WRIST) {
            // Also for phones that do not feel themselves turn: across like a key, up and down.
            float turn = 2.5f * settings.wristSpeed / getHeight();
            if (!finger.done && wrist >= 0) PhoneRuntime.turn(wrist, -dy * turn, 0, -dx * turn);
        } else if (c != null && c.kind == MOVE + PhoneRuntime.SLASH) {
            float wayX = x - finger.startX, wayY = finger.startY - y;
            if (finger.done || Math.hypot(wayX, wayY) < 14 * dp) return;
            finger.done = true;
            finish(c, wayX, wayY);
        } else if ((c == null || c.kind >= MOVE && c.kind <= MOVE + PhoneRuntime.BOW && !finger.done) && finger.moved) {
            // Across the whole screen: about the width of what it shows.
            float turn = (float) Math.toRadians(settings.fov) / getHeight() * 1.6f * settings.lookSpeed;
            PhoneRuntime.look(-dx * turn, -dy * turn);
        }
    }

    private void up(Finger finger, float x, float y) {
        long now = SystemClock.uptimeMillis();
        Control c = finger.control;
        if (finger.arm >= 0) PhoneRuntime.let(finger.arm);
        if (editing) {
            if (c == null) return;
            if (finger.moved) settings.setPlace(c.name, c.x / getWidth(), c.y / getHeight());
            else if (c.kind == OPTIONS) setEditing(false);
            return;
        }
        if (c == null) {
            if (finger.arm >= 0) {
                press(grip(finger.arm), false);
                lifted[finger.arm] = 0;
            } else if (finger.hand >= 0) {
                PhoneRuntime.release(finger.hand);
                if (finger.grabs) press(grip(finger.hand), false);
                lifted[finger.hand] = now;
            } else if (!hands && !finger.moved && now - finger.start < TAP_MILLIS) {
                if (settings.climbs) PhoneRuntime.poke(across(x), upward(y));
                else PhoneRuntime.tap(across(x), upward(y));
            }
        } else if (c.kind == STICK) {
            c.pressed = false;
            c.dx = c.dy = 0;
            PhoneRuntime.stick(PhoneRuntime.TOUCH, c.hand, 0, 0);
        } else if (c.kind == OPTIONS) {
            host.openMenu();
        } else if (c.kind == WRIST) {
            if (finger.done) return;
            c.pressed = false;
            if (wrist >= 0) PhoneRuntime.straighten(wrist);
            wrist = -1;
        } else if (c.kind >= MOVE && c.kind <= MOVE + PhoneRuntime.BOW) {
            if (!finger.done) finish(c, 0, 0);
        } else if (c.kind >= 0) {
            c.pressed = false;
            boolean grip = grips(c) && !settings.climbs;
            // A short press of a grip keeps the hand closed until the next.
            c.latched = grip && settings.latchGrips && now - c.since < LATCH_MILLIS && !c.latched;
            PhoneRuntime.button(PhoneRuntime.TOUCH, c.kind, c.latched ? 1 : 0);
        }
    }

    private Control grip(int hand) {
        for (Control c : controls)
            if (c.kind == (hand == 0 ? PhoneRuntime.LEFT_GRIP : PhoneRuntime.RIGHT_GRIP)) return c;
        throw new IllegalStateException();
    }

    private void press(Control c, boolean on) {
        c.pressed = on;
        if (on) c.latched = false;
        PhoneRuntime.button(PhoneRuntime.TOUCH, c.kind, on ? 1 : 0);
    }

    /** Releases everything held, as when the game leaves the screen. */
    void letGo() {
        fingers.clear();
        for (Control c : controls) {
            c.pressed = c.latched = false;
            c.dx = c.dy = 0;
            if (c.kind >= 0) PhoneRuntime.button(PhoneRuntime.TOUCH, c.kind, 0);
            else if (c.kind == STICK) PhoneRuntime.stick(PhoneRuntime.TOUCH, c.hand, 0, 0);
        }
        PhoneRuntime.release(0);
        PhoneRuntime.release(1);
        PhoneRuntime.let(0);
        PhoneRuntime.let(1);
        PhoneRuntime.drop();
        wrist = lastPunch = -1;
        invalidate();
    }
}
