// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.util.ArrayList;
import java.util.List;

/**
 * Where the touch controls are on a screen of any size. Uses only java.*, so that
 * it can be tested that none lies on another.
 */
final class Layout {
    private Layout() {}

    /** The screen that all of them have room on, in dp. On a smaller one everything shrinks. */
    static final float WIDTH = 740, HEIGHT = 330;

    /** A control of the app's own: those of the two controllers, and a few for the app itself. */
    static final class Own {
        final String name;
        final Profile.Place home;
        final float radius;  // dp
        Own(String name, String side, float x, float y, float radius) {
            this.name = name;
            home = new Profile.Place(side, x, y);
            this.radius = radius;
        }
    }
    static final Own[] OWN = {
        new Own("leftStick", "left", 96, 92, 58),
        new Own("rightStick", "right", 214, 70, 46),
        new Own("leftTrigger", "left", 58, 250, 31),
        new Own("leftGrip", "left", 132, 236, 31),
        new Own("rightTrigger", "right", 60, 222, 36),
        new Own("rightGrip", "right", 140, 214, 31),
        new Own("a", "right", 106, 62, 27),
        new Own("b", "right", 50, 118, 27),
        new Own("x", "left", 206, 58, 24),
        new Own("y", "left", 206, 118, 24),
        new Own("leftClick", "left", 206, 170, 22),
        new Own("rightClick", "right", 214, 141, 22),
        new Own("walk", "middle", -130, -36, 24),  // only in a room (mixed reality)
        new Own("mode", "middle", -64, -36, 24),
        new Own("options", "middle", 0, -36, 20),
        new Own("menu", "middle", 56, -36, 20),
        new Own("moves", "middle", 114, -36, 24),
    };
    static Own own(String name) {
        for (Own one : OWN) if (one.name.equals(name)) return one;
        return null;
    }

    // Where a button goes that has no place yet, the easiest to reach first: between and above the app's own.
    private static final Object[][] ROOM = {{"right", 158f, 124f}, {"right", 280f, 156f}, {"right", 290f, 92f}, {"right", 214f, 194f}, {"left", 268f, 88f}, {"left", 268f, 150f},
            {"left", 206f, 220f}, {"right", 276f, 218f}, {"left", 268f, 212f}, {"right", 124f, 278f}, {"right", 190f, 262f}, {"left", 176f, 280f}, {"left", 110f, 298f},
            {"right", 60f, 294f}, {"left", 48f, 186f}, {"left", 110f, 180f}, {"right", 290f, 30f}, {"left", 268f, 30f}};

    /** How many pixels a dp of the controls has. */
    static float unit(float width, float height, float density, float scale) { return Math.min(density * scale, Math.min(width / WIDTH, height / HEIGHT)); }

    /** The middle of something of that size, all of which is on the screen: x and y in pixels. */
    static float[] middle(Profile.Place at, float radius, float width, float height, float unit) {
        float x, y;
        if (at.side.equals(Profile.Place.FREE)) {
            x = at.x * width;
            y = at.y * height;
        } else {
            x = at.side.equals("middle") ? width / 2 + at.x * unit : at.side.equals("right") ? width - at.x * unit : at.x * unit;
            y = at.y < 0 ? -at.y * unit : height - at.y * unit;
        }
        return new float[] {within(x, radius, width), within(y, radius, height)};
    }
    private static float within(float at, float radius, float size) { return size < 2 * radius ? size / 2 : Math.max(radius, Math.min(size - radius, at)); }

    /** The same place, counted from the corner it is next to, or from the middle: there it is as far from the thumb on any screen. */
    static Profile.Place anchor(float x, float y, float width, float height, float unit) {
        float up = y < 0.3f * height ? -Math.max(1, y / unit) : (height - y) / unit;
        if (x < 0.4f * width) return new Profile.Place("left", x / unit, up);
        if (x > 0.6f * width) return new Profile.Place("right", (width - x) / unit, up);
        return new Profile.Place("middle", (x - width / 2) / unit, up);
    }

    static final float CROSS = 34;  // dp
    /** Where the cross is that takes a throw back, for a button there: a thumb's stretch away, above it if there is room, and
     *  on none of the others if that can be. */
    static float[] cross(float x, float y, List<float[]> others, float width, float height, float unit) {
        float r = CROSS * unit;
        float[] first = null;
        for (int far = 150; far <= 210; far += 20) for (int turn = 0; turn <= 180; turn += 15) for (int way = -1; way < 2; way += 2) {
            // Towards the middle of the screen before the edge.
            double angle = Math.toRadians(90 + turn * way * (x > width / 2 ? -1 : 1));
            float[] at = {x + (float) Math.cos(angle) * far * unit, y - (float) Math.sin(angle) * far * unit, r};
            if (at[0] < r || at[1] < r || at[0] > width - r || at[1] > height - r) continue;
            if (free(at, others)) return at;
            if (first == null) first = at;
        }
        return first == null ? new float[] {width / 2, height / 2, r} : first;
    }

    /** Gives each of the profile's buttons that has none a place where nothing else is. */
    static void settle(Profile profile, float width, float height, float unit) {
        for (Profile.Pad pad : profile.pads) if (pad.at == null) pad.at = room(profile, pad, width, height, unit);
    }
    private static Profile.Place room(Profile profile, Profile.Pad pad, float width, float height, float unit) {
        List<float[]> taken = new ArrayList<>();
        for (Own own : OWN) if (!profile.hidden.contains(own.name)) taken.add(circle(place(profile, own), size(profile, own), width, height, unit));
        for (Profile.Pad other : profile.pads) if (other != pad && other.at != null) taken.add(circle(other.at, other.size, width, height, unit));
        for (Object[] one : ROOM) {
            Profile.Place at = new Profile.Place((String) one[0], (Float) one[1], (Float) one[2]);
            if (free(circle(at, pad.size, width, height, unit), taken)) return at;
        }
        // Anywhere, from the middle down and outwards; right in the middle, where the editor's own card is, only at last.
        for (float from : new float[] {0.13f, 0}) for (float y = 0.62f; y > 0.1f; y -= 0.09f) for (float x = from; x < 0.48f; x += 0.045f) for (int side = -1; side < 2; side += 2) {
            Profile.Place at = new Profile.Place(Profile.Place.FREE, 0.5f + side * x, y);
            if (free(circle(at, pad.size, width, height, unit), taken)) return at;
        }
        return new Profile.Place(Profile.Place.FREE, 0.5f, 0.6f);
    }
    static Profile.Place place(Profile profile, Own own) {
        Profile.Place moved = profile.moved.get(own.name);
        return moved == null ? own.home : moved;
    }
    static float size(Profile profile, Own own) { return own.radius * profile.sized.getOrDefault(own.name, 1f); }
    private static float[] circle(Profile.Place at, float radius, float width, float height, float unit) {
        float[] middle = middle(at, radius * unit, width, height, unit);
        return new float[] {middle[0], middle[1], radius * unit};
    }
    private static boolean free(float[] one, List<float[]> taken) {
        for (float[] other : taken) if (Math.hypot(one[0] - other[0], one[1] - other[1]) < one[2] + other[2]) return false;
        return true;
    }
}
