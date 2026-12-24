package com.flatplay.lab;

import android.app.Activity;
import android.app.NativeActivity;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

import java.lang.reflect.Method;

/**
 * Gear VR had a touchpad and a Back key on the headset itself, and what its remote
 * did came as theirs, too. Some games of that time know nothing else.
 */
final class Touchpad {
    // PhoneRuntime.pad's.
    private static final int PRESSED = 1, BACK = 2, LEFT = 4, RIGHT = 8, UP = 16, DOWN = 32;
    private static final int STEPS = 6;  // so many pictures a slide of the finger takes

    private int before, slide, step;
    private long since;
    private boolean down;

    // Of its own accord Android answers Back by ending the screen, and the game with it: it is only for games that listen.
    private static boolean listens(Class<?> game) {
        try {
            return own(game.getMethod("dispatchKeyEvent", KeyEvent.class)) || own(game.getMethod("onKeyDown", int.class, KeyEvent.class))
                    || own(game.getMethod("onKeyUp", int.class, KeyEvent.class)) || own(game.getMethod("onBackPressed"));
        } catch (NoSuchMethodException | LinkageError unknown) {
            return false;
        }
    }
    private static boolean own(Method method) { return !method.getDeclaringClass().getName().startsWith("android."); }
    private Class<?> asked;
    private boolean listens;

    /** Once for each of the screen's pictures. */
    void follow(Activity game, int now) {
        if (game instanceof NativeActivity) return;  // it reads the remote itself, and gets no touches from its screen
        if (asked != game.getClass()) listens = listens(asked = game.getClass());
        int news = now & ~before, gone = before & ~now;
        if (news == 0 && gone == 0 && step == 0) return;
        int later = step > 0 ? PRESSED : 0;  // a press that begins during a slide is news still when that is over
        before = now & ~later | before & later;
        if (listens && (news & BACK) != 0) game.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK));
        if (listens && (gone & BACK) != 0) game.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK));
        if (step > 0) {
            if (step < STEPS) touch(game, MotionEvent.ACTION_MOVE, step++);
            else {
                touch(game, MotionEvent.ACTION_UP, step);
                step = 0;
            }
            return;
        }
        if ((news & PRESSED) != 0) {
            slide = 0;
            touch(game, MotionEvent.ACTION_DOWN, 0);
        } else if (down && (now & PRESSED) == 0) touch(game, MotionEvent.ACTION_UP, 0);
        else if (!down && (news & (LEFT | RIGHT | UP | DOWN)) != 0) {
            slide = news;
            step = 1;
            touch(game, MotionEvent.ACTION_DOWN, 0);
        }
    }

    private void touch(Activity game, int action, int at) {
        long now = SystemClock.uptimeMillis();
        if (action == MotionEvent.ACTION_DOWN) since = now;
        down = action != MotionEvent.ACTION_UP;
        View window = game.getWindow().getDecorView();
        float way = Math.min(window.getWidth(), window.getHeight()) * 0.35f * at / STEPS;
        float x = window.getWidth() / 2f + ((slide & RIGHT) != 0 ? way : (slide & LEFT) != 0 ? -way : 0);
        float y = window.getHeight() / 2f + ((slide & DOWN) != 0 ? way : (slide & UP) != 0 ? -way : 0);
        MotionEvent event = MotionEvent.obtain(since, now, action, x, y, 0);
        event.setSource(InputDevice.SOURCE_TOUCHSCREEN);
        game.dispatchTouchEvent(event);
        event.recycle();
    }
}
