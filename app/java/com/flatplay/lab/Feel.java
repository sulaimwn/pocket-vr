// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.app.Activity;
import android.content.Context;
import android.content.pm.ActivityInfo;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.util.DisplayMetrics;
import android.view.Surface;

import java.util.HashSet;
import java.util.Set;

/** What the phone itself feels: it is turned, tilted or shaken. Goes to the touch controls and to the head. */
final class Feel implements SensorEventListener {
    private final SensorManager sensors;
    private final PhoneSettings settings;
    private final Set<Integer> felt = new HashSet<>();
    private Activity activity;
    private PhoneControls controls;
    private boolean locked, still;
    private long turned, shaken, swung;
    private int swings;
    private float swungBy;

    Feel(Context context, PhoneSettings settings) {
        sensors = (SensorManager) context.getSystemService(Context.SENSOR_SERVICE);
        this.settings = settings;
    }

    /** For these controls on this screen from now on; null for none. */
    void on(Activity activity, PhoneControls controls) {
        if (this.activity != activity) locked = false;
        this.activity = activity;
        this.controls = controls;
        turned = 0;
        if (controls == null) stop();
        else check();
    }
    void stop() {
        if (sensors != null) sensors.unregisterListener(this);
        felt.clear();
    }
    /** While something else is open over the controls. */
    void rest(boolean still) { this.still = still; }

    private void feel(int what, boolean on) {
        if (sensors == null || on == felt.contains(what)) return;
        Sensor sensor = sensors.getDefaultSensor(what);
        if (sensor == null) return;
        if (on) sensors.registerListener(this, sensor, SensorManager.SENSOR_DELAY_GAME);
        else sensors.unregisterListener(this, sensor);
        if (on) felt.add(what);
        else felt.remove(what);
    }

    /** Listens to what the buttons need now, a few times a second. */
    void check() {
        if (controls == null || activity == null) return;
        boolean tilts = controls.feelsTilt(), turns = settings.gyro > 0 || controls.wrist() >= 0;
        feel(Sensor.TYPE_GYROSCOPE, settings.gyro > 0 || controls.hasWrist());
        feel(Sensor.TYPE_GRAVITY, tilts);
        feel(Sensor.TYPE_LINEAR_ACCELERATION, controls.hasKey("shake"));
        // A phone that is tilted on purpose does not turn its picture round for that.
        boolean lock = tilts || turns;
        if (lock == locked || lock && !sideways()) return;  // while this screen opens, the display may still be upright
        locked = lock;
        activity.setRequestedOrientation(!lock ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE : reversed() ? ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE : ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
    }
    @SuppressWarnings("deprecation")
    private boolean sideways() {
        DisplayMetrics size = new DisplayMetrics();
        activity.getWindowManager().getDefaultDisplay().getRealMetrics(size);
        return size.widthPixels > size.heightPixels;
    }
    @SuppressWarnings("deprecation")
    private boolean reversed() {
        int rotation = activity.getWindowManager().getDefaultDisplay().getRotation();
        return rotation == Surface.ROTATION_270 || rotation == Surface.ROTATION_180;
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onSensorChanged(SensorEvent event) {
        if (controls == null || activity == null || still) {
            turned = 0;
            return;
        }
        // The sensors' axes are the phone's, held upright; the game is held on its side. Some tablets are on theirs by nature.
        int rotation = activity.getWindowManager().getDefaultDisplay().getRotation();
        float x = event.values[0], y = event.values[1];
        switch (event.sensor.getType()) {
            case Sensor.TYPE_GYROSCOPE: turn(event, rotation); break;
            case Sensor.TYPE_LINEAR_ACCELERATION: shake(event); break;
            case Sensor.TYPE_GRAVITY: {
                // Which way is up on the screen, whose right side is the phone's top or bottom. Flat on a table it is neither.
                float up = rotation == Surface.ROTATION_270 ? -x : rotation == Surface.ROTATION_90 ? x : rotation == Surface.ROTATION_180 ? -y : y;
                float right = rotation == Surface.ROTATION_270 ? y : rotation == Surface.ROTATION_90 ? -y : rotation == Surface.ROTATION_180 ? -x : x;
                if (Math.hypot(up, right) > 2.5f) controls.tilted((float) Math.atan2(-right, Math.abs(up)));
                break;
            }
            default: break;
        }
    }

    private void turn(SensorEvent event, int rotation) {
        long last = turned;
        turned = event.timestamp;
        int wrist = controls.wrist();
        boolean looks = settings.gyro == 2 || settings.gyro == 1 && controls.aims();
        if (!looks && wrist < 0 || last == 0) return;
        float dt = Math.min((event.timestamp - last) * 1e-9f, 0.05f), x = event.values[0], y = event.values[1];
        float yaw = rotation == Surface.ROTATION_90 ? x : rotation == Surface.ROTATION_270 ? -x : rotation == Surface.ROTATION_180 ? -y : y;
        float pitch = rotation == Surface.ROTATION_90 ? -y : rotation == Surface.ROTATION_270 ? y : rotation == Surface.ROTATION_180 ? -x : x;
        if (wrist >= 0) controls.body().turn(wrist, pitch * dt * settings.wristSpeed, yaw * dt * settings.wristSpeed, event.values[2] * dt * settings.wristSpeed);
        else PhoneRuntime.look(yaw * dt, pitch * dt);
    }

    // To and fro at least three times in a row, much harder than anyone holds a phone.
    private void shake(SensorEvent event) {
        float x = event.values[0], y = event.values[1];
        if (Math.sqrt(x * x + y * y + event.values[2] * event.values[2]) < 16) return;
        float by = Math.abs(x) > Math.abs(y) ? x : y;
        if (event.timestamp - swung > 400_000_000L) swings = 0;
        if (swings > 0 && Math.signum(by) == Math.signum(swungBy)) return;
        swungBy = by;
        swung = event.timestamp;
        if (++swings < 3 || event.timestamp - shaken < 800_000_000L) return;
        shaken = event.timestamp;
        swings = 0;
        if (controls.key("shake", true)) controls.key("shake", false);
    }

    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}
}
