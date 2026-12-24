// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

/**
 * A little person who does what the buttons say, seen from behind and to the
 * right: to try them without a game. What moves is a rig of its own (jni.cpp).
 */
@SuppressLint("ViewConstructor")
final class Figure extends View {
    private static final int BODY = 0xff93a7b3, FAR = 0xff6d808c, LEFT = 0xff58a6ff, RIGHT = PhoneControls.ACCENT, FLOOR = 0xff2a333b;

    private final float[] pose = new float[27];
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private Canvas canvas;
    private float middleX, middleY, zoom, bodyX;
    boolean blades;       // it holds one in each hand
    float bladeUp;        // degrees that they stand above where the hand points
    float across = 0.5f;  // where in this view it stands

    Figure(Context context) {
        super(context);
        paint.setStrokeCap(Paint.Cap.ROUND);
    }

    // --- A few vectors -------------------------------------------------------------------
    private static float[] v(float x, float y, float z) { return new float[] {x, y, z}; }
    private static float[] add(float[] a, float[] b, float times) { return v(a[0] + b[0] * times, a[1] + b[1] * times, a[2] + b[2] * times); }
    private static float dot(float[] a, float[] b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
    private static float length(float[] a) { return (float) Math.sqrt(dot(a, a)); }
    private static float[] unit(float[] a) { return add(v(0, 0, 0), a, 1 / Math.max(1e-5f, length(a))); }
    private float[] at(int i) { return v(pose[i], pose[i + 1], pose[i + 2]); }
    // This way of the pose whose rotation begins at i.
    private float[] turn(int i, float[] way) {
        float x = pose[i], y = pose[i + 1], z = pose[i + 2], w = pose[i + 3];
        float[] twice = v(2 * (y * way[2] - z * way[1]), 2 * (z * way[0] - x * way[2]), 2 * (x * way[1] - y * way[0]));
        return v(way[0] + w * twice[0] + y * twice[2] - z * twice[1], way[1] + w * twice[1] + z * twice[0] - x * twice[2], way[2] + w * twice[2] + x * twice[1] - y * twice[0]);
    }

    // --- From the room to the screen: from 52 degrees to the right of its back, a little from above ----------
    private static final float SIDE = (float) Math.sin(Math.toRadians(52)), BACK = (float) Math.cos(Math.toRadians(52)), DISTANCE = 3.6f, RISE = 0.24f;
    private float[] screen(float[] p) {
        float x = p[0] - bodyX, y = p[1] - 1.0f, z = p[2];
        float right = x * BACK - z * SIDE, ahead = -x * SIDE - z * BACK;
        float up = y - RISE * -ahead * 0.35f, far = DISTANCE + ahead;
        float scale = zoom * DISTANCE / Math.max(0.6f, far);
        return new float[] {middleX + right * scale, middleY - up * scale, scale};
    }
    private void bone(float[] a, float[] b, float thick, int color) {
        float[] from = screen(a), to = screen(b);
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(color);
        paint.setStrokeWidth(Math.max(1, thick * (from[2] + to[2]) / 2));
        canvas.drawLine(from[0], from[1], to[0], to[1], paint);
    }
    private void ball(float[] a, float radius, int color, boolean full) {
        float[] at = screen(a);
        paint.setStyle(full ? Paint.Style.FILL : Paint.Style.STROKE);
        paint.setColor(color);
        paint.setStrokeWidth(0.014f * at[2]);
        canvas.drawCircle(at[0], at[1], radius * at[2], paint);
    }

    // The joint between two bones of these lengths, which bends that way.
    private static float[] joint(float[] from, float[] to, float upper, float lower, float[] bends) {
        float[] along = add(to, from, -1);
        float far = Math.max(0.05f, length(along));
        if (far >= upper + lower) return add(from, along, upper / (upper + lower));
        along = unit(along);
        float part = (upper * upper - lower * lower + far * far) / (2 * far);
        float out = (float) Math.sqrt(Math.max(0, upper * upper - part * part));
        float[] side = unit(add(bends, along, -dot(bends, along)));
        return add(add(from, along, part), side, out);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        this.canvas = canvas;
        PhoneRuntime.pose(pose);
        middleX = getWidth() * across;
        middleY = getHeight() * 0.56f;
        zoom = getHeight() / 2.75f;
        float[] head = at(0), feet = v(pose[25], 0, pose[26]);
        bodyX = feet[0];
        float[] right = turn(3, v(1, 0, 0));
        right = unit(v(right[0], 0, right[2]));
        float[] ahead = v(right[2], 0, -right[0]), up = v(0, 1, 0), down = v(0, -1, 0);

        for (int i = -4; i <= 4; i++) {
            bone(v(bodyX + i * 0.4f, 0, -1.6f), v(bodyX + i * 0.4f, 0, 1.6f), 0.008f, FLOOR);
            bone(v(bodyX - 1.6f, 0, i * 0.4f), v(bodyX + 1.6f, 0, i * 0.4f), 0.008f, FLOOR);
        }

        boolean lies = head[1] < 0.45f;
        float[] neck = add(add(head, up, lies ? -0.05f : -0.14f), ahead, -0.05f), hips;
        if (lies) hips = add(v(neck[0], 0.13f, neck[2]), ahead, -0.52f);
        else hips = v(feet[0] + (head[0] - feet[0]) * 0.35f, Math.max(0.2f, neck[1] - 0.52f), feet[2] + (head[2] - feet[2]) * 0.35f + 0.04f);

        feet[1] = lies ? 0 : Math.max(0, hips[1] - 0.94f);  // in a jump they leave the floor

        // The far side first.
        arm(0, neck, right, ahead);
        leg(-1, hips, feet, right, ahead, lies);
        bone(neck, hips, 0.17f, BODY);
        bone(add(add(neck, right, -0.17f), up, -0.06f), add(add(neck, right, 0.17f), up, -0.06f), 0.09f, BODY);
        leg(1, hips, feet, right, ahead, lies);
        bone(neck, add(head, down, 0.05f), 0.07f, BODY);
        ball(add(head, ahead, -0.04f), 0.115f, BODY, true);
        float[] looks = turn(3, v(0, 0, -1)), eyes = add(head, looks, 0.06f);
        float[] visor = turn(3, v(0.075f, 0, 0));
        bone(add(eyes, visor, -1), add(eyes, visor, 1), 0.075f, 0xff1d242a);
        arm(1, neck, right, ahead);
        postInvalidateOnAnimation();
    }

    private void leg(int side, float[] hips, float[] feet, float[] right, float[] ahead, boolean lies) {
        int color = side < 0 ? FAR : BODY;
        float[] hip = add(hips, right, 0.09f * side), foot = lies ? add(add(hip, ahead, -0.84f), v(0, 1, 0), -0.07f) : add(add(feet, right, 0.12f * side), v(0, 1, 0), 0.04f);
        float[] knee = joint(hip, foot, 0.45f, 0.45f, lies ? v(0, -1, 0) : ahead);
        bone(hip, knee, 0.10f, color);
        bone(knee, foot, 0.085f, color);
        bone(foot, add(foot, ahead, lies ? -0.05f : 0.14f), 0.07f, color);
    }

    private void arm(int hand, float[] neck, float[] right, float[] ahead) {
        int i = 7 + 9 * hand, color = hand == 0 ? LEFT : RIGHT;
        float side = hand == 0 ? -1 : 1;
        float[] shoulder = add(add(neck, right, 0.19f * side), v(0, 1, 0), -0.06f), at = at(i), points = turn(i + 3, v(0, 0, -1));
        float[] elbow = joint(shoulder, at, 0.30f, 0.28f, add(add(v(0, -0.8f, 0), right, 0.5f * side), ahead, -0.3f));
        bone(shoulder, elbow, 0.085f, color);
        bone(elbow, at, 0.07f, color);
        boolean closed = pose[i + 7] > 0.5f, pulls = pose[i + 8] > 0.5f;
        if (blades) {
            double up = Math.toRadians(bladeUp);
            float[] tip = add(at, turn(i + 3, v(0, (float) Math.sin(up), (float) -Math.cos(up))), 1);
            bone(at, tip, 0.045f, hand == 0 ? 0x60ff4d4d : 0x604d8dff);
            bone(at, tip, 0.016f, hand == 0 ? 0xffff8080 : 0xff9dc0ff);
        } else bone(at, add(at, points, 0.17f), 0.03f, pulls ? 0xffff5a4d : 0xffdfe7ea);
        ball(at, 0.055f, closed ? 0xffffffff : 0xff14191d, true);
        ball(at, 0.055f, color, false);
    }
}
