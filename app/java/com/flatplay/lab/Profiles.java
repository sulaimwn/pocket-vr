// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.Properties;

/**
 * The profiles there are: the built-in ones, one for each kind of game, and the
 * player's own, each a file in the app's folder that both the library and a game's
 * process read. And which game is played with which. Uses only java.*.
 */
final class Profiles {
    static final String STANDARD = "standard";

    private Profiles() {}

    // --- The built-in ones ---------------------------------------------------------------
    private static final String[] TEXTS = {
        """
        name Standard
        icon \uD83C\uDFAE
        about Everything the two controllers have. "Moves" shows a few buttons more.
        pads hidden
        button crouch
        at right 158 124
        tap crouch
        stays yes
        always yes
        button throw
        at right 290 92
        tap throw
        button slash
        at right 280 156
        tap slash
        button punch
        at right 214 194
        tap punch
        button block
        at left 268 88
        tap block
        button bow
        at left 268 150
        tap bow
        button wrist
        at left 206 220
        tap wrist
        """, """
        name Shooter
        icon \uD83D\uDD2B
        about Guns: aim, reload, hold with both hands, crouch, lean round corners, and holsters on your body.
        stance gun
        focus 15
        crosshair yes
        button aim
        at right 158 124
        size 28
        tap aim
        button crouch
        at right 280 156
        tap crouch
        stays yes
        button reload
        at right 214 194
        tap reload
        button hands
        at right 276 218
        size 24
        tap two_hands
        stays yes
        button throw
        at right 290 92
        tap throw
        button left
        at left 48 186
        size 22
        tap lean_left
        button right
        at left 110 180
        size 22
        tap lean_right
        button hip
        at left 268 88
        tap hip
        button shoulder
        at left 268 150
        tap shoulder
        button chest
        at left 268 212
        size 24
        tap chest
        button floor
        at left 206 220
        size 24
        tap floor
        """, """
        name Beat & rhythm
        icon \uD83C\uDFB5
        about A blade under each thumb: swipe through the blocks. Tilt the phone to lean, Duck is in both corners. A quick tap clicks.
        start hands
        finger blade
        stance blades
        tilt yes
        lean 0.45
        hide leftStick rightStick leftTrigger leftGrip rightGrip a b x y leftClick rightClick
        put rightTrigger right 34 294
        scale rightTrigger 0.7
        button duck
        at left 36 36
        size 28
        tap duck
        button duck2
        at right 36 36
        size 28
        tap duck
        """, """
        name Gorilla
        icon \uD83E\uDD8D
        about Run, leap and climb by your arms. The left stick runs, a drag on Grab pulls you along.
        climbs yes
        stick arms
        arm 1.2
        hide x y leftClick rightClick
        button leap
        at right 158 124
        size 28
        tap leap
        button launch
        at right 280 156
        tap launch
        button tag
        at right 290 92
        tap tag
        button wallright
        at right 214 194
        tap wall_right
        button wallleft
        at left 206 118
        tap wall_left
        button climb
        at left 268 150
        tap climb
        button brake
        at left 268 88
        tap brake
        """, """
        name Boxing
        icon \uD83E\uDD4A
        about One big button for each fist: tap to jab, swipe across to hook, up for an uppercut, down for the body. The stick walks.
        stance guard
        stick walks
        crouch 0.7
        hide rightStick a b x y leftClick rightClick
        button right
        name Right fist
        icon \uD83E\uDD1C
        at right 112 100
        size 56
        tap jab@right
        up uppercut@right
        down body_blow@right
        left hook@right
        right hook@right
        button left
        name Left fist
        icon \uD83E\uDD1B
        at left 230 96
        size 48
        tap jab@left
        up uppercut@left
        down body_blow@left
        left hook@left
        right hook@left
        button block
        at right 232 60
        size 30
        tap block
        button duck
        at right 232 130
        tap duck
        button slipleft
        at left 206 180
        size 24
        tap lean_left
        button slipright
        at left 264 180
        size 24
        tap lean_right
        button flurry
        at right 232 190
        size 24
        tap flurry
        """, """
        name Swords
        icon \u2694\uFE0F
        about A big button for your blade: swipe to slash that way, tap to stab, hold to raise it for a chop.
        button blade
        name Blade
        icon \u2694\uFE0F
        at right 306 104
        size 44
        tap stab
        hold chop
        swipe slash
        button crouch
        at right 158 124
        tap crouch
        stays yes
        button throw
        at right 214 194
        tap throw
        button spin
        at right 292 180
        size 24
        tap spin
        button tome
        at right 276 238
        size 24
        tap to_me
        button block
        at left 268 88
        tap block
        button shield
        at left 268 150
        tap shield@other
        button shoulder
        at left 268 212
        size 24
        tap shoulder
        button hip
        at left 206 220
        size 24
        tap hip
        """, """
        name Climbing
        icon \uD83E\uDDD7
        about Grab reaches out to what you look at and holds on; drag to pull yourself along.
        climbs yes
        button climb
        at right 158 124
        size 28
        tap climb
        button pullup
        at right 280 156
        tap pull_up
        button crouch
        at right 290 92
        tap crouch
        stays yes
        button hip
        at left 268 88
        tap hip
        button leanl
        at left 48 186
        size 22
        tap lean_left
        button leanr
        at left 110 180
        size 22
        tap lean_right
        """, """
        name Bow & arrow
        icon \uD83C\uDFF9
        about Hold Bow to draw, drag to aim, let go to shoot.
        crosshair yes
        button bow
        at right 298 110
        size 40
        tap bow
        button crouch
        at right 158 124
        tap crouch
        stays yes
        button shoulder
        at left 268 88
        tap shoulder
        button throw
        at right 214 194
        tap throw
        button leanl
        at left 48 186
        size 22
        tap lean_left
        button leanr
        at left 110 180
        size 22
        tap lean_right
        """, """
        name Sport
        icon \uD83C\uDFBE
        about Rackets, clubs, balls and rods. Hold any of them for a harder stroke.
        button stroke
        name Racket
        icon \uD83C\uDFBE
        at right 306 104
        size 44
        tap forehand
        left forehand
        right backhand
        down smash
        up toss@other
        button crouch
        at right 158 124
        tap crouch
        stays yes
        button basket
        at right 214 194
        tap basket
        button underarm
        at right 290 182
        tap underarm
        button putt
        at left 268 88
        tap putt
        button golf
        at left 268 150
        tap golf
        button bat
        at left 268 212
        size 24
        tap bat
        button cast
        at left 206 220
        size 24
        tap cast
        button reel
        at right 276 240
        size 24
        tap reel
        """, """
        name Driving & flying
        icon \uD83D\uDE97
        about Tap Wheel to take hold of it, then tilt the phone to steer.
        tilt yes
        lean 0
        button wheel
        at left 280 96
        size 36
        tap wheel
        stays yes
        button back
        at right 290 92
        tap look_back
        button lever
        at right 280 156
        tap lever
        button reach
        at right 158 124
        tap reach
        button reach2
        at left 268 170
        tap reach@left
        """, """
        name Hang out
        icon \uD83D\uDC4B
        about Say it with your hands: wave, point, clap, dance.
        button crouch
        at right 158 124
        tap crouch
        stays yes
        button wave
        at right 280 156
        tap wave
        button thumb
        at right 290 92
        tap thumb
        button clap
        at right 214 194
        tap clap
        button dance
        at right 276 218
        size 24
        tap dance
        stays yes
        button point
        at left 268 88
        tap point
        button five
        at left 268 150
        tap high_five
        button bump
        at left 206 220
        size 24
        tap fist_bump
        button cheer
        at left 268 212
        size 24
        tap cheer
        button nod
        at left 176 280
        size 24
        tap nod
        button no
        at left 110 298
        size 24
        tap shake_head
        button shrug
        at right 124 278
        size 24
        tap shrug
        button tpose
        at right 190 262
        size 24
        tap t_pose
        stays yes
        """, """
        name Adventure
        icon \uD83E\uDDED
        about Puzzles, simulators and survival: reach for things, use them, and carry them on your body.
        button reach
        at right 158 124
        size 28
        tap reach
        button crouch
        at right 280 156
        tap crouch
        stays yes
        button floor
        at right 290 92
        tap floor
        button poke
        at right 214 194
        tap poke
        button lever
        at right 276 218
        size 24
        tap lever
        button mouth
        at right 190 262
        size 24
        tap mouth
        button hip
        at left 268 88
        tap hip
        button shoulder
        at left 268 150
        tap shoulder
        button wrist
        at left 206 220
        size 24
        tap wrist
        button key
        at left 268 212
        size 24
        tap turn_key
        """};
    private static final String[] IDS = {STANDARD, "shooter", "rhythm", "gorilla", "boxing", "swords", "climbing", "bow", "sport", "driving", "social", "adventure"};

    static List<Profile> builtIn() {
        List<Profile> out = new ArrayList<>();
        for (int i = 0; i < IDS.length; i++) out.add(builtIn(i));
        return out;
    }
    static Profile builtIn(String id) {
        for (int i = 0; i < IDS.length; i++) if (IDS[i].equals(id)) return builtIn(i);
        return null;
    }
    private static Profile builtIn(int i) { return Profile.read(IDS[i], "Pocket VR controls 1\n" + TEXTS[i], true); }

    // --- The player's own ----------------------------------------------------------------
    private static File folder(File appData) { return new File(appData, "files/controls"); }
    private static File file(File appData, String id) { return new File(folder(appData), Profile.id(id) + ".txt"); }

    static List<Profile> own(File appData) {
        List<Profile> out = new ArrayList<>();
        String[] files = folder(appData).list((folder, name) -> name.endsWith(".txt"));
        if (files == null) return out;
        Arrays.sort(files);
        for (String file : files) {
            Profile one = load(appData, file.substring(0, file.length() - 4));
            if (one != null) out.add(one);
        }
        out.sort((a, b) -> a.name.compareToIgnoreCase(b.name));
        return out;
    }

    private static Profile load(File appData, String id) {
        try {
            return Profile.read(id, new String(Files.readAllBytes(file(appData, id).toPath()), StandardCharsets.UTF_8), false);
        } catch (IOException none) {
            return null;
        }
    }

    /** Null when there is none of that name (any more). */
    static Profile get(File appData, String id) {
        Profile own = builtIn(id);
        if (own != null) return own;
        return id == null || id.isEmpty() ? null : load(appData, id);
    }

    static void save(File appData, Profile profile) throws IOException {
        if (profile.builtIn) throw new IOException("a built-in profile stays as it is");
        folder(appData).mkdirs();
        write(file(appData, profile.id), profile.text().getBytes(StandardCharsets.UTF_8));
    }

    /** The games that were played with it choose by themselves again. */
    static void delete(File appData, String id) throws IOException {
        Properties games = games(appData);
        if (games.values().removeIf(id::equals)) store(appData, games);
        Files.deleteIfExists(file(appData, id).toPath());
    }

    /** When it was last changed, 0 for a built-in one. */
    static long changed(File appData, String id) { return file(appData, id).lastModified(); }

    /** A file name for a new one. */
    static String unused(File appData, String name) {
        String word = Profile.id(name.replace(' ', '-'));
        if (word.isEmpty()) word = "own";
        String id = word;
        for (int n = 2; file(appData, id).exists() || Arrays.asList(IDS).contains(id); n++) id = word + "-" + n;
        return id;
    }

    /** Another that is called the same makes the list hard to read. */
    static String unusedName(File appData, String name) {
        List<String> taken = new ArrayList<>();
        for (Profile one : builtIn()) taken.add(one.name.toLowerCase(Locale.ROOT));
        for (Profile one : own(appData)) taken.add(one.name.toLowerCase(Locale.ROOT));
        String out = Profile.line(name);
        for (int n = 2; taken.contains(out.toLowerCase(Locale.ROOT)); n++) {
            String number = " " + n, short_ = Profile.line(name);
            out = short_.substring(0, Math.min(short_.length(), Profile.LONGEST - number.length())) + number;
        }
        return out;
    }

    // --- Which game with which -------------------------------------------------------------
    private static File chosen(File appData) { return new File(folder(appData), "games"); }
    private static Properties games(File appData) {
        Properties out = new Properties();
        try (FileInputStream in = new FileInputStream(chosen(appData))) {
            out.load(in);
        } catch (IOException | IllegalArgumentException none) {
            // Nothing was chosen yet.
        }
        return out;
    }
    private static void store(File appData, Properties games) throws IOException {
        folder(appData).mkdirs();
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        games.store(out, null);
        write(chosen(appData), out.toByteArray());
    }

    /** The one the player chose for this game, or null. */
    static String choice(File appData, String game) {
        String id = games(appData).getProperty(game);
        return id != null && get(appData, id) != null ? id : null;
    }
    /** With null the app chooses. */
    static void choose(File appData, String game, String id) throws IOException {
        Properties games = games(appData);
        if (id == null) games.remove(game);
        else games.setProperty(game, id);
        store(appData, games);
    }
    static List<String> gamesWith(File appData, String id) {
        List<String> out = new ArrayList<>();
        games(appData).forEach((game, one) -> { if (id.equals(one)) out.add((String) game); });
        Collections.sort(out);
        return out;
    }

    static Profile of(File appData, String game, String label) {
        String id = choice(appData, game);
        return get(appData, id != null ? id : guess(game, label));
    }

    private static void write(File file, byte[] text) throws IOException {
        File whole = new File(file.getPath() + ".new");  // the older one stays until all of this is on the disk
        try (FileOutputStream out = new FileOutputStream(whole)) {
            out.write(text);
            Game.sync(out);
        } catch (IOException e) {
            whole.delete();
            throw e;
        }
        Files.move(whole.toPath(), file.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }

    // --- What kind of game it is, by its name ----------------------------------------------
    // The first line with a match counts: the clearest signs come first. A sign of several words must be there as it stands.
    private static final String[][] SIGNS = {
        {"gorilla", "gorilla", "gorillas", "monke", "monkey", "monkeys", "ape", "apes", "chimp", "capuchin", "baboon", "banana", "yeeps", "animal company", "big scary", "penguin paradise"},
        {"rhythm", "beat", "beats", "saber", "beatsaber", "synth", "rhythm", "ragnarock", "audica", "ohshape", "drum", "drums", "audio trip", "audioshield", "music", "trombone"},
        {"boxing", "boxing", "boxer", "box", "creed", "knockout", "boxvr", "fitxr", "bodycombat", "thrill of the fight", "punch", "punching", "fists"},
        {"bow", "archery", "archer", "archers", "arrow", "arrows", "bow", "bows", "in death", "elven assassin", "quiver"},
        {"climbing", "climb", "climbing", "climber", "climbey", "everest", "mountain", "parkour"},
        {"sport", "tennis", "golf", "pong", "bowling", "bowl", "basketball", "baseball", "cricket", "badminton", "racket", "racquet", "gym class", "disc", "darts", "dart", "fishing", "volleyball",
            "hockey", "football", "soccer", "sports", "sport", "billiards", "pickleball", "pool", "skeeball", "carnival", "nfl"},
        {"driving", "race", "racing", "racer", "kart", "karts", "drive", "driver", "driving", "car", "cars", "rally", "speedway", "flight", "flying", "pilot", "plane", "planes", "warplanes",
            "ultrawings", "airplane", "helicopter", "truck", "motorbike", "moto", "coaster"},
        {"shooter", "shooter", "shoot", "shooting", "gun", "guns", "gunfight", "pistol", "sniper", "rifle", "war", "warfare", "weapon", "weapons", "bullet", "bullets", "zombie", "zombies", "soldier",
            "sheriff", "western", "commando", "onward", "pavlov", "contractors", "superhot", "robo recall", "arizona sunshine", "resident evil", "saints sinners", "walking dead", "medal of honor",
            "population one", "breachers", "ghosts of tabor", "hyper dash", "zero caliber", "into the radius", "drop dead", "blaston", "vail", "espire", "sniper elite", "crisis brigade",
            "larcenauts", "fracked", "space pirate", "quake", "doom", "lambda 1vr", "half life", "wolfenstein", "rtcw", "laser tag", "lasertag", "paintball", "tabor", "exfil"},
        {"swords", "sword", "swords", "blade", "blades", "samurai", "ninja", "knight", "knights", "gladiator", "sorcery", "battle talent", "until you fall", "gorn", "hellsweeper", "broken edge",
            "dungeons", "dungeon", "swordsman", "viking", "katana", "asgard", "wrath", "warrior"},
        {"social", "vrchat", "rec room", "recroom", "horizon", "chat", "hangout", "party", "meeting", "social"},
        {"adventure", "simulator", "escape", "expect you to die", "red matter", "green hell", "survival", "puzzle", "puzzling", "wizard", "wizards", "myst", "cook", "cooking", "kitchen", "chef", "craft",
            "horror", "detective", "mystery"},
        // Only when nothing above says otherwise.
        {"boxing", "fight", "fighter", "fighting"},
    };

    /** The built-in profile for a game that nobody chose one for. */
    static String guess(String game, String label) {
        String name = words(label), id = words(game);
        if (id.replace(" ", "").contains("gorilla")) return "gorilla";  // its many fan games, whatever they are called
        // What the game calls itself says more than its package, in which the maker's name is, too.
        for (String said : new String[] {name, id})
            for (String[] signs : SIGNS) for (int i = 1; i < signs.length; i++)
                if (said.contains(" " + signs[i] + " ")) return signs[0];
        return STANDARD;
    }
    /** "com.maker.TheGame2" as " com maker the game 2 ". */
    static String words(String text) {
        return " " + text.replaceAll("(\\p{Ll})(\\p{Lu})", "$1 $2").replaceAll("(\\p{L})(\\p{Nd})", "$1 $2").replaceAll("[^\\p{L}\\p{Nd}]+", " ").trim().toLowerCase(Locale.ROOT) + " ";
    }
}
