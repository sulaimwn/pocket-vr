// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;

import java.io.File;

/** The player's choices for one game on a phone's screen, kept with the game's own data. */
final class PhoneSettings {
    private final SharedPreferences store;

    float lookSpeed, fov, height, reach, pull, opacity, scale, throwStrength, wristSpeed;
    boolean gyro, latchGrips, vibration, padLooks, showControls;
    boolean climbs;  // the grips reach out, hold on and pull; a tap pokes
    boolean moves;   // the buttons for moves of the whole arm are there
    boolean leftHanded, takesArrow;
    int hiddenMoves; // a bit for each the player does not want (PhoneControls.MOVES)
    boolean room;    // the game is told of a room around the player, for mixed reality
    int rate, lines, leftStick;
    int hands;               // what the player holds: 0 the controllers, 1 nothing, 2 the one remote of Gear VR and Oculus Go
    private final boolean movesByHands, handsOnly, seesRoom;
    private boolean told;

    PhoneSettings(Context context) {
        store = context.getSharedPreferences("flat_phone", Context.MODE_PRIVATE);
        // Gorilla Tag and its many kin know no other way to move.
        movesByHands = context.getPackageName().toLowerCase(java.util.Locale.ROOT).contains("gorilla");
        // Unity's and Unreal's say this only when they mean it. Godot's often do, and take controllers.
        handsOnly = needs("oculus.software.handtracking") && !GameContext.game().has("libgodot_android.so");
        // The last one is a game that ended when it was told of no room (scene.cpp): it gets one from now on.
        File missed = new File(context.getDataDir(), "marks.missed");
        if (missed.delete()) store.edit().putBoolean("room", true).apply();
        seesRoom = needs("com.oculus.feature.PASSTHROUGH") || GameContext.asksForRoom();
        read();
    }

    // What the game's manifest says it cannot do without.
    private static boolean needs(String feature) {
        PackageInfo about = GameContext.about();
        if (about != null && about.reqFeatures != null) for (FeatureInfo f : about.reqFeatures)
            if (feature.equals(f.name) && (f.flags & FeatureInfo.FLAG_REQUIRED) != 0) return true;
        return false;
    }

    private void read() {
        lookSpeed = store.getFloat("lookSpeed", 1);
        fov = store.getFloat("fov", 75);
        height = store.getFloat("height", 1.6f);
        reach = store.getFloat("reach", 0.6f);
        pull = store.getFloat("pull", 1);
        opacity = store.getFloat("opacity", 0.5f);
        scale = store.getFloat("scale", 1);
        gyro = store.getBoolean("gyro", false);
        hands = store.getInt("hands", handsOnly ? 1 : GameContext.takesRemote() ? 2 : 0);
        leftStick = store.getInt("leftStick", movesByHands ? PhoneRuntime.STICK_SWINGS_ARMS : handsOnly ? PhoneRuntime.STICK_WALKS : PhoneRuntime.STICK_GAME);
        latchGrips = store.getBoolean("latchGrips", true);
        climbs = store.getBoolean("climbs", movesByHands || handsOnly);
        room = store.getBoolean("room", seesRoom);
        vibration = store.getBoolean("vibration", true);
        padLooks = store.getBoolean("padLooks", true);
        showControls = store.getBoolean("showControls", true);
        moves = store.getBoolean("moves", false);
        hiddenMoves = store.getInt("hiddenMoves", 0);
        leftHanded = store.getBoolean("leftHanded", false);
        takesArrow = store.getBoolean("takesArrow", false);
        throwStrength = store.getFloat("throwStrength", 1);
        wristSpeed = store.getFloat("wristSpeed", 1.5f);
        rate = store.getInt("rate", 60);
        lines = store.getInt("lines", 900);
    }

    void save() {
        store.edit().putFloat("lookSpeed", lookSpeed).putFloat("fov", fov).putFloat("height", height)
                .putFloat("reach", reach).putFloat("pull", pull).putFloat("opacity", opacity).putFloat("scale", scale)
                .putBoolean("gyro", gyro).putInt("leftStick", leftStick).putBoolean("latchGrips", latchGrips)
                .putBoolean("climbs", climbs).putInt("hands", hands).putBoolean("room", room)
                .putBoolean("vibration", vibration).putBoolean("padLooks", padLooks)
                .putBoolean("moves", moves).putInt("hiddenMoves", hiddenMoves).putBoolean("leftHanded", leftHanded)
                .putBoolean("takesArrow", takesArrow).putFloat("throwStrength", throwStrength).putFloat("wristSpeed", wristSpeed)
                .putBoolean("showControls", showControls).putInt("rate", rate).putInt("lines", lines).apply();
        apply();
    }

    /** Where the player moved a control, as fractions of the screen; null where it was left. */
    float[] place(String control) {
        if (!store.contains(control + ".x")) return null;
        return new float[] {store.getFloat(control + ".x", 0), store.getFloat(control + ".y", 0)};
    }

    void setPlace(String control, float x, float y) {
        store.edit().putFloat(control + ".x", x).putFloat(control + ".y", y).apply();
    }

    void reset() {
        store.edit().clear().apply();
        read();
        apply();
    }

    void apply() {
        PhoneRuntime.set(PhoneRuntime.VERTICAL_FOV, fov);
        PhoneRuntime.set(PhoneRuntime.EYE_HEIGHT, height);
        PhoneRuntime.set(PhoneRuntime.REACH, reach);
        PhoneRuntime.set(PhoneRuntime.LEFT_STICK_USE, leftStick);
        PhoneRuntime.set(PhoneRuntime.REFRESH_RATE, rate);
        PhoneRuntime.set(PhoneRuntime.THROW_STRENGTH, throwStrength);
        PhoneRuntime.set(PhoneRuntime.TAKES_ARROW, takesArrow ? 1 : 0);
        PhoneRuntime.set(PhoneRuntime.BARE_HANDS, hands == 1 ? 1 : 0);
        PhoneRuntime.set(PhoneRuntime.REMOTE, hands == 2 ? 1 : 0);
        if (!told) {  // a game may ask once, and count on it from then on
            PhoneRuntime.set(PhoneRuntime.SEES_ROOM, room ? 1 : 0);
            PhoneRuntime.set(PhoneRuntime.HEADSET, GameContext.headset());
        }
        told = true;
        // A gorilla's arms are long. Elsewhere a hand reaches as far as the player set it.
        PhoneRuntime.set(PhoneRuntime.ARM_LENGTH, movesByHands ? 1.2f : Math.max(reach, 0.6f));
        PhoneRuntime.vibration = vibration;
    }
}
