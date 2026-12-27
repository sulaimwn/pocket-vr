// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;

import java.io.File;
import java.io.IOException;

/**
 * The player's choices for one game on a phone's screen, kept with the game's own
 * data. How hands and sticks behave comes from the profile it is played with, but
 * for what the player changed for this game alone.
 */
final class PhoneSettings {
    private final SharedPreferences store;
    private final File appData;        // where the profiles are
    private final Game game;           // null where a profile is tried without one
    private Profile profile;
    private long read;                 // when the profile's file was changed that was read

    float lookSpeed, fov, height, reach, pull, opacity, scale, throwStrength, wristSpeed, handTilt, sights;
    boolean latchGrips, vibration, padLooks, showControls, clicks;
    boolean climbs;  // the grips reach out, hold on and pull; a tap pokes
    boolean pads;    // the buttons of the profile are there
    boolean leftHanded, takesArrow;
    int room;        // what the game is told of a room around the player, for mixed reality: 0 nothing, 1 that it can be seen, 2 its walls and furniture, too
    int rate, lines, leftStick;
    int gyro;        // turning the phone turns the view: 0 never, 1 while aiming, 2 always
    int hands;       // what the player holds: 0 the controllers, 1 nothing, 2 the one remote of Gear VR and Oculus Go
    float crouch, lean;
    float bladeUp, beamUp;   // degrees that a blade, and the beam a game's menus are clicked with, stand above where the hand points
    boolean smallByGrip;     // the game takes magazines and pins with the grip
    // Only the profile has these.
    boolean startHands, crosshair, tilt;
    boolean oneHand;         // the whole screen moves the better one
    int finger;      // what one does where the hands are on the screen: Profile.MOVES_HAND and so on
    float slow;
    private final boolean handsOnly, inRoom;
    private final int usualRoom;
    private boolean told;
    private boolean plain;             // the profile alone counts, while it is being changed

    PhoneSettings(Context context) {
        store = context.getSharedPreferences("flat_phone", Context.MODE_PRIVATE);
        appData = GameContext.current().getBaseContext().getDataDir();
        game = GameContext.game();
        // Unity's and Unreal's say this only when they mean it. Godot's often do, and take controllers.
        handsOnly = needs("oculus.software.handtracking") && !game.has("libgodot_android.so");
        // Meta's kits write that a game can do without where it plays both ways.
        inRoom = needs(CAMERAS);
        usualRoom = inRoom || GameContext.asksForRoom() ? 2 : names(CAMERAS) ? 1 : 0;
        renew();
        renewRoom();
        // The last one is a game that ended when it was told of no room (scene.cpp): it gets one from now on.
        File missed = new File(context.getDataDir(), "marks.missed");
        if (missed.delete()) store.edit().putInt("roomLevel", 2).apply();
        profile = load();
        read();
    }

    /** To try a profile without a game. What is changed here is the profile. */
    PhoneSettings(Context context, Profile profile) {
        store = context.getSharedPreferences("flat_phone_tried", Context.MODE_PRIVATE);
        store.edit().clear().apply();
        appData = context.getDataDir();
        game = null;
        handsOnly = inRoom = false;
        usualRoom = 0;
        this.profile = profile;
        read();
    }

    // What the game's manifest says it cannot do without.
    private static boolean needs(String feature) {
        PackageInfo about = GameContext.about();
        if (about != null && about.reqFeatures != null) for (FeatureInfo f : about.reqFeatures)
            if (feature.equals(f.name) && (f.flags & FeatureInfo.FLAG_REQUIRED) != 0) return true;
        return false;
    }

    private static final String CAMERAS = "com.oculus.feature.PASSTHROUGH";
    private static boolean names(String feature) {
        PackageInfo about = GameContext.about();
        if (about != null && about.reqFeatures != null) for (FeatureInfo f : about.reqFeatures) if (feature.equals(f.name)) return true;
        return false;
    }

    // --- The profile -----------------------------------------------------------------------
    Profile profile() { return profile; }
    File appData() { return appData; }
    /** Null where a profile is tried without one. */
    Game game() { return game; }

    private Profile load() {
        Profile out = Profiles.of(appData, game);
        read = Profiles.changed(appData, out.id);
        // What was changed for this game alone was a change to the profile it was played with then.
        if (!out.id.equals(store.getString(OF, out.id))) forget(out.id);
        else if (!store.contains(OF)) store.edit().putString(OF, out.id).apply();
        return out;
    }
    private static final String OF = "changesOf";
    private void forget(String profile) {
        SharedPreferences.Editor editor = store.edit().putString(OF, profile);
        for (String key : new String[] {"climbs", "leftStick", "latchGrips", "pads", "crouch", "lean", "bladeUp", "smallByGrip"}) editor.remove(key);
        for (Layout.Own own : Layout.OWN) editor.remove(own.name + ".x").remove(own.name + ".y");
        editor.apply();
    }
    /** Whether the player changed or chose another one meanwhile, in the library. */
    boolean stale() { return game != null && (!Profiles.of(appData, game).id.equals(profile.id) || Profiles.changed(appData, profile.id) != read); }

    /** Another one: it counts as it is, without what was changed for this game before. */
    void play(Profile next) {
        plain = false;
        profile = next;
        read = Profiles.changed(appData, next.id);
        forget(next.id);
        read();
        apply();
    }
    /** The one that whole() began, when the player is done with it. */
    void playWhole(Profile next) {
        // A game for bare hands climbs and walks by itself. A profile cannot say no to that, so the game's own choice stays.
        boolean stays = handsOnly && !climbed && !next.on(Profile.CLIMBS), stands = handsOnly && stick == PhoneRuntime.STICK_GAME && next.way(Profile.STICK) == 0;
        play(next);
        if (!stays && !stands) return;
        if (stays) climbs = false;
        if (stands) leftStick = PhoneRuntime.STICK_GAME;
        save();
    }
    private boolean climbed;
    private int stick;
    void choose(String id) throws IOException {
        if (game != null) Profiles.choose(appData, game.name, id);
        play(game == null ? Profiles.get(appData, id) : load());
    }
    void reload() {
        plain = false;
        profile = load();
        read();
        apply();
    }
    /** One that is being changed: it is shown as it is. play() or reload() ends that. */
    void show(Profile changing) {
        plain = true;
        profile = changing;
        read();
        apply();
    }
    /** A built-in profile with what was changed for this game alone, as one of the player's own. */
    Profile whole(float width, float height, float unit) {
        Profile out = profile.copy(profile.id, profile.name);
        climbed = climbs;
        stick = leftStick;
        // What follows from the game itself does not belong in a profile.
        if (climbs != usualClimbs()) out.choose(Profile.CLIMBS, climbs ? 1 : 0);
        if (leftStick != usualStick()) out.choose(Profile.STICK, leftStick);
        out.choose(Profile.GRIPS, latchGrips ? 0 : 1);
        out.choose(Profile.PADS, pads ? 0 : 1);
        out.choose(Profile.CROUCH, crouch);
        out.choose(Profile.LEAN, lean);
        out.choose(Profile.BLADE, bladeUp);
        if (smallByGrip != usualSmall()) out.choose(Profile.SMALL, smallByGrip ? 2 : 1);
        for (Layout.Own own : Layout.OWN) {
            float[] moved = place(own.name);
            if (moved != null) out.moved.put(own.name, Layout.anchor(moved[0] * width, moved[1] * height, width, height, unit));
        }
        return out;
    }
    /** What to tell about the profile when a game is played with it for the first time; null later on. */
    String news() {
        if (profile.id.equals(store.getString("told", ""))) return null;
        store.edit().putString("told", profile.id).apply();
        return "Controls: " + profile.face + " " + profile.name + ". Others, and your own: \u2699";
    }

    // Until version 0.1.53 every choice was written down, also those that nobody made, and six buttons could be shown.
    private void renew() {
        if (store.getInt("version", 1) >= 2) return;
        SharedPreferences.Editor editor = store.edit().putInt("version", 2);
        if (!store.getAll().isEmpty()) {
            boolean gorilla = game.name.toLowerCase(java.util.Locale.ROOT).contains("gorilla");
            if (store.getBoolean("climbs", false) == (gorilla || handsOnly)) editor.remove("climbs");
            if (store.getInt("leftStick", 0) == (gorilla ? PhoneRuntime.STICK_SWINGS_ARMS : handsOnly ? PhoneRuntime.STICK_WALKS : PhoneRuntime.STICK_GAME)) editor.remove("leftStick");
            if (store.getBoolean("latchGrips", true)) editor.remove("latchGrips");
            if (store.getBoolean("moves", false)) editor.putBoolean("pads", true);
            if (store.getBoolean("gyro", false)) editor.putInt("gyroMode", 2);
            try {
                keepButtons(gorilla);
            } catch (IOException e) {
                android.util.Log.w("FlatPlay", "keeping the buttons of an older version", e);
            }
            editor.remove("moves").remove("hiddenMoves").remove("gyro");
            for (String one : SIX) editor.remove(one + ".x").remove(one + ".y");
        }
        editor.apply();
    }
    // Until version 0.1.64 there was a room or none, and that was written down whether or not the player had chosen it.
    private void renewRoom() {
        if (!store.contains("room")) return;
        boolean had = store.getBoolean("room", false);
        SharedPreferences.Editor editor = store.edit().remove("room");
        if (had != (usualRoom == 2)) editor.putInt("roomLevel", had ? 2 : 0);
        editor.apply();
    }
    private static final String[] SIX = {"throw", "slash", "punch", "block", "bow", "wrist"};  // as hiddenMoves counted them
    // Who had put the buttons elsewhere finds them there, in a profile of the player's own.
    private void keepButtons(boolean gorilla) throws IOException {
        int hidden = store.getInt("hiddenMoves", 0);
        boolean moved = hidden != 0;
        for (Layout.Own own : Layout.OWN) moved |= place(own.name) != null;
        for (String one : SIX) moved |= place(one) != null;
        if (!moved || Profiles.choice(appData, game.name) != null) return;
        String name = Profiles.unusedName(appData, game.label + " as before");
        Profile out = Profiles.builtIn(Profiles.STANDARD).copy(Profiles.unused(appData, name), name);
        out.about = "Your buttons as you had them before there were profiles.";
        for (Layout.Own own : Layout.OWN) if (place(own.name) != null) out.moved.put(own.name, placed(own.name));
        for (int i = 0; i < SIX.length; i++) {
            if ((hidden & 1 << i) != 0) out.pads.remove(out.pad(SIX[i]));
            else if (place(SIX[i]) != null) out.pad(SIX[i]).at = placed(SIX[i]);
        }
        out.pad("crouch").at = null;  // it is new: where there is room
        out.choose(Profile.PADS, store.getBoolean("moves", false) ? 0 : 1);
        out.choose(Profile.CLIMBS, store.getBoolean("climbs", gorilla) ? 1 : 0);
        out.choose(Profile.STICK, Math.max(0, Math.min(2, store.getInt("leftStick", gorilla ? PhoneRuntime.STICK_SWINGS_ARMS : PhoneRuntime.STICK_GAME))));
        out.choose(Profile.GRIPS, store.getBoolean("latchGrips", true) ? 0 : 1);
        if (gorilla) out.choose(Profile.ARM, 1.2f);
        Profiles.save(appData, out);
        Profiles.choose(appData, game.name, out.id);
        forget(out.id);
    }
    private Profile.Place placed(String control) { return new Profile.Place(Profile.Place.FREE, place(control)[0], place(control)[1]); }

    private void read() {
        lookSpeed = store.getFloat("lookSpeed", 1);
        fov = store.getFloat("fov", 75);
        height = store.getFloat("height", 1.6f);
        reach = store.getFloat("reach", 0.6f);
        pull = store.getFloat("pull", 1);
        opacity = store.getFloat("opacity", 0.5f);
        scale = store.getFloat("scale", 1);
        gyro = store.getInt("gyroMode", 0);
        hands = store.getInt("hands", handsOnly ? 1 : game != null && GameContext.takesRemote() ? 2 : 0);
        room = store.getInt("roomLevel", usualRoom);
        vibration = store.getBoolean("vibration", true);
        padLooks = store.getBoolean("padLooks", true);
        showControls = store.getBoolean("showControls", true);
        clicks = store.getBoolean("clicks", true);
        leftHanded = store.getBoolean("leftHanded", false);
        takesArrow = store.getBoolean("takesArrow", false);
        throwStrength = store.getFloat("throwStrength", 1);
        wristSpeed = store.getFloat("wristSpeed", 1.5f);
        handTilt = store.getFloat("handTilt", 0);
        sights = store.getFloat("sights", 0.09f);
        beamUp = store.getFloat("beamUp", usualBeam());
        rate = store.getInt("rate", 60);
        lines = store.getInt("lines", 900);
        leftStick = usualStick();
        latchGrips = profile.way(Profile.GRIPS) == 0;
        climbs = usualClimbs();
        pads = !profile.on(Profile.PADS);
        crouch = profile.number(Profile.CROUCH);
        lean = profile.number(Profile.LEAN);
        bladeUp = profile.number(Profile.BLADE);
        smallByGrip = usualSmall();
        if (!plain) {
            leftStick = store.getInt("leftStick", leftStick);
            latchGrips = store.getBoolean("latchGrips", latchGrips);
            climbs = store.getBoolean("climbs", climbs);
            pads = store.getBoolean("pads", pads);
            crouch = store.getFloat("crouch", crouch);
            lean = store.getFloat("lean", lean);
            bladeUp = store.getFloat("bladeUp", bladeUp);
            smallByGrip = store.getBoolean("smallByGrip", smallByGrip);
        }
        startHands = profile.on(Profile.START);
        oneHand = profile.on(Profile.ONE);
        finger = profile.way(Profile.FINGER);
        crosshair = profile.on(Profile.CROSSHAIR);
        tilt = profile.on(Profile.TILT);
        slow = profile.number(Profile.SLOW);
    }
    // A game that is played with bare hands alone has no stick to walk with.
    private int usualStick() { return handsOnly && profile.way(Profile.STICK) == 0 ? PhoneRuntime.STICK_WALKS : profile.way(Profile.STICK); }
    private boolean usualClimbs() { return handsOnly || profile.on(Profile.CLIMBS); }
    // What is known of the game, unless the profile says otherwise.
    private boolean usualSmall() { return profile.way(Profile.SMALL) == 0 ? game != null && Profiles.smallByGrip(game.name) : profile.way(Profile.SMALL) == 2; }
    private float usualBeam() { return game == null ? 0 : Profiles.beam(game.name); }

    void save() {
        if (plain) {  // what is changed while a profile is tried is not this game's
            apply();
            return;
        }
        SharedPreferences.Editor editor = store.edit().putFloat("lookSpeed", lookSpeed).putFloat("fov", fov).putFloat("height", height)
                .putFloat("reach", reach).putFloat("pull", pull).putFloat("opacity", opacity).putFloat("scale", scale)
                .putInt("gyroMode", gyro).putInt("hands", hands)
                .putBoolean("vibration", vibration).putBoolean("padLooks", padLooks).putBoolean("clicks", clicks)
                .putBoolean("leftHanded", leftHanded).putBoolean("takesArrow", takesArrow)
                .putFloat("throwStrength", throwStrength).putFloat("wristSpeed", wristSpeed).putFloat("handTilt", handTilt).putFloat("sights", sights)
                .putBoolean("showControls", showControls).putInt("rate", rate).putInt("lines", lines);
        if (room == usualRoom) editor.remove("roomLevel"); else editor.putInt("roomLevel", room);
        // Only what is not the profile's: the rest changes with it.
        if (leftStick == usualStick()) editor.remove("leftStick"); else editor.putInt("leftStick", leftStick);
        if (latchGrips == (profile.way(Profile.GRIPS) == 0)) editor.remove("latchGrips"); else editor.putBoolean("latchGrips", latchGrips);
        if (climbs == usualClimbs()) editor.remove("climbs"); else editor.putBoolean("climbs", climbs);
        if (pads == !profile.on(Profile.PADS)) editor.remove("pads"); else editor.putBoolean("pads", pads);
        if (Math.abs(crouch - profile.number(Profile.CROUCH)) < 0.005f) editor.remove("crouch"); else editor.putFloat("crouch", crouch);
        if (Math.abs(lean - profile.number(Profile.LEAN)) < 0.005f) editor.remove("lean"); else editor.putFloat("lean", lean);
        if (Math.abs(bladeUp - profile.number(Profile.BLADE)) < 0.5f) editor.remove("bladeUp"); else editor.putFloat("bladeUp", bladeUp);
        if (Math.abs(beamUp - usualBeam()) < 0.5f) editor.remove("beamUp"); else editor.putFloat("beamUp", beamUp);
        if (smallByGrip == usualSmall()) editor.remove("smallByGrip"); else editor.putBoolean("smallByGrip", smallByGrip);
        editor.apply();
        apply();
    }

    /** Where the player moved a control before there were profiles, as fractions of the screen; null where it was left. */
    float[] place(String control) {
        if (plain || !store.contains(control + ".x")) return null;
        return new float[] {store.getFloat(control + ".x", 0), store.getFloat(control + ".y", 0)};
    }

    void reset() {
        store.edit().clear().putInt("version", 2).putString(OF, profile.id).apply();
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
        PhoneRuntime.set(PhoneRuntime.CROUCH_TO, crouch);
        PhoneRuntime.set(PhoneRuntime.LEAN_BY, lean);
        PhoneRuntime.set(PhoneRuntime.FOCUS, profile.number(Profile.FOCUS));
        PhoneRuntime.set(PhoneRuntime.STANCE, profile.way(Profile.STANCE));
        PhoneRuntime.set(PhoneRuntime.FINGER_HOLDS, finger);
        PhoneRuntime.set(PhoneRuntime.BLADE_UP, bladeUp);
        PhoneRuntime.set(PhoneRuntime.BEAM_UP, beamUp);
        PhoneRuntime.set(PhoneRuntime.SMALL_BY, smallByGrip ? 1 : 0);
        PhoneRuntime.set(PhoneRuntime.HAND_TILT, handTilt);
        PhoneRuntime.set(PhoneRuntime.SIGHTS, sights);
        PhoneRuntime.set(PhoneRuntime.MAIN_HAND, leftHanded && hands != 2 ? 0 : 1);
        if (!told && game != null) {  // a game may ask once, and count on it from then on
            // One that plays both ways begins in its own world, unless the player gave it more of the room than it asks for.
            PhoneRuntime.set(PhoneRuntime.SEES_ROOM, room == 2 && (inRoom || store.contains("roomLevel")) ? 3 : room);
            PhoneRuntime.set(PhoneRuntime.MARKS, GameContext.asksForMarks() ? 1 : 0);
            PhoneRuntime.set(PhoneRuntime.HEADSET, GameContext.headset());
        }
        told = true;
        // A gorilla's arms are long. Elsewhere a hand reaches as far as the player set it.
        float arm = profile.number(Profile.ARM);
        PhoneRuntime.set(PhoneRuntime.ARM_LENGTH, arm > 0 ? arm : Math.max(reach, 0.6f));
        PhoneRuntime.vibration = vibration;
    }
}
