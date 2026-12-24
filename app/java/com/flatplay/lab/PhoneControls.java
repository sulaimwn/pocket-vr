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
 * holds its hand where the finger is.
 */
@SuppressLint("ViewConstructor")
final class PhoneControls extends View {
    interface Host {
        void openMenu();
    }

    private static final int STICK = -1, MODE = -2, OPTIONS = -3, WALK = -4;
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
    };

    private final PhoneSettings settings;
    private final Host host;
    private final float dp;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final SparseArray<Finger> fingers = new SparseArray<>();
    private final long[] lifted = new long[2];
    private boolean hands, editing;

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
        unit = Math.min(unit, Math.min(w / 600, h / 285));  // however large the player wants them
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
        return editing || settings.showControls || c.kind == OPTIONS || c.kind == MODE || c.kind == WALK;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int alpha = Math.round(255 * settings.opacity);
        for (Control c : controls) {
            if (!shown(c)) continue;
            boolean on = c.pressed || c.latched || (c.kind == MODE && hands) || (c.kind == WALK && settings.leftStick == PhoneRuntime.STICK_WALKS);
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
        } else if (c == null && finger.moved) {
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
        invalidate();
    }
}
