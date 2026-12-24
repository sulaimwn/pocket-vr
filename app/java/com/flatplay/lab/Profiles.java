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
    static final String[] TEXTS = {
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
        """,
        """
        name Shooter
        icon \uD83D\uDD2B
        about Guns: aim, reload, hold with both hands, crouch, lean round corners, and holsters on your body. RT is under your thumb.
        stance gun
        focus 15
        crosshair yes
        put rightStick right 322 70
        scale rightStick 0.8
        put rightClick right 322 132
        put rightTrigger right 126 112
        scale rightTrigger 1.1
        put a right 56 62
        put b right 46 128
        button aim
        at right 214 62
        size 30
        tap aim
        button reload
        at right 204 138
        size 32
        name Reload
        icon \uD83D\uDD0B
        tap upper 100 > reload
        left upper 100 > reload_vest
        down gun_belt
        up rack
        right bolt
        button crouch
        at right 262 110
        size 25
        tap crouch
        stays yes
        button throw
        at right 60 222
        size 30
        tap throw
        button hands
        at right 212 200
        size 25
        tap two_hands
        stays yes
        button floor
        at right 276 172
        size 24
        tap floor
        button holsters
        at left 272 96
        size 38
        name Holsters
        tap hip
        up shoulder
        left chest
        right hip
        down belt
        button grenade
        at left 268 170
        tap grenade
        button leanl
        at left 48 186
        size 22
        tap lean_left
        button leanr
        at left 110 180
        size 22
        tap lean_right
        """,
        """
        name Shooting gallery
        icon \uD83C\uDFAF
        about Touch a target: the gun on that side points at it and fires. Reload points the gun at the floor. Tilt the phone to dodge.
        start hands
        finger gun
        stance gun
        focus 15
        tilt yes
        lean 0.4
        hide leftStick rightStick leftTrigger rightTrigger leftGrip rightGrip a b x y leftClick rightClick
        button reload
        at right 40 40
        size 30
        name Reload
        icon \uD83D\uDD0B
        tap tip_down@right
        button reload2
        at left 40 40
        size 30
        name Reload
        icon \uD83D\uDD0B
        tap tip_down@left
        button duck
        at right 110 36
        size 28
        tap duck
        button duck2
        at left 110 36
        size 28
        tap duck
        """,
        """
        name Beat & rhythm
        icon \uD83C\uDFB5
        about A blade under each thumb. Swipe the way the arrow points, a little before the block arrives. In menus a tap clicks. Tilt the phone to dodge walls.
        start hands
        finger spin
        stance blades
        blade 40
        tilt yes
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
        """,
        """
        name Gorilla
        icon \uD83E\uDD8D
        about Run, leap and climb by your arms. The left stick runs. Leap: tap to go ahead, swipe up to jump, to a side to kick off that wall, down to stop.
        climbs yes
        stick arms
        arm 1.2
        hide x y leftClick rightClick rightStick
        put a right 48 44
        put b right 48 116
        button leap
        at right 130 98
        size 42
        name Leap
        icon \uD83D\uDC38
        tap leap
        hold launch
        up spring
        down brake
        left wall_left
        right wall_right
        button tree
        at right 218 128
        size 28
        name Tree
        tap pinch
        button tag
        at right 218 60
        size 28
        tap tag
        button ledge
        at right 206 192
        name Ledge
        icon \uD83E\uDDB8
        tap haul
        hold hang
        button gap
        at right 280 94
        size 24
        name Gap
        tap corner
        button swim
        at right 274 162
        size 24
        tap swim
        button climb
        at left 206 118
        tap climb
        button pullup
        at left 206 58
        size 24
        tap pull_up
        """,
        """
        name Boxing
        icon \uD83E\uDD4A
        about One big button for each fist: tap to jab, swipe across to hook, up for an uppercut, down for the body. The stick walks.
        stance guard
        stick walks
        crouch 0.7
        hide rightStick a b x y leftClick rightClick
        button right
        at right 112 100
        size 56
        name Right fist
        icon \uD83E\uDD1C
        tap punch@right
        up uppercut@right
        down body_blow@right
        left hook@right
        right hook@right
        button left
        at left 230 96
        size 48
        name Left fist
        icon \uD83E\uDD1B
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
        at right 232 128
        tap duck
        button slipleft
        at left 206 180
        size 24
        tap lean_left
        button slipright
        at left 264 180
        size 24
        tap lean_right
        button weave
        at right 232 190
        size 24
        tap weave
        button press
        at right 290 158
        size 24
        name Press
        tap poke
        """,
        """
        name Swords
        icon \u2694\uFE0F
        about A big button for your blade: swipe to slash that way, tap to stab, hold to raise it for a chop.
        put rightStick right 322 70
        scale rightStick 0.8
        put rightClick right 322 132
        button blade
        at right 226 84
        size 46
        name Blade
        icon \u2694\uFE0F
        tap stab
        hold chop
        swipe slash
        button block
        at right 158 140
        size 24
        tap fend
        button crouch
        at right 250 156
        size 25
        tap crouch
        stays yes
        button throw
        at right 206 196
        size 25
        tap throw
        button spin
        at right 268 212
        size 24
        tap spin
        button tome
        at right 314 188
        size 24
        tap to_me
        button holsters
        at left 272 96
        size 38
        name Holsters
        tap hip
        up shoulder
        left chest
        right hip
        down belt
        button shield
        at left 268 170
        tap shield@other
        button guard
        at left 206 222
        size 24
        tap block
        """,
        """
        name Bow & arrow
        icon \uD83C\uDFF9
        about Hold Bow to draw, drag to aim, let go to shoot. Slide to the cross to keep the arrow.
        crosshair yes
        put rightStick right 322 70
        scale rightStick 0.8
        put rightClick right 322 132
        button bow
        at right 226 84
        size 44
        tap bow
        button crouch
        at right 250 154
        size 25
        tap crouch
        stays yes
        button throw
        at right 158 140
        size 24
        tap throw
        button holsters
        at left 272 96
        size 38
        name Holsters
        tap hip
        up shoulder
        left chest
        right hip
        down belt
        button shield
        at left 268 170
        tap shield@other
        button leanl
        at left 48 186
        size 22
        tap lean_left
        button leanr
        at left 110 180
        size 22
        tap lean_right
        """,
        """
        name Magic
        icon \u2728
        about Hold a spell to charge it, let go to throw it where you look. Pull brings far things to your hand.
        put rightStick right 322 70
        scale rightStick 0.8
        put rightClick right 322 132
        button fireball
        at right 226 84
        size 40
        tap fireball
        button push
        at right 158 140
        size 25
        tap force_push
        button blast
        at right 250 152
        size 25
        tap blast
        button tome
        at right 206 196
        size 25
        tap to_me
        button circles
        at right 268 212
        size 24
        tap circles
        button shield
        at left 272 96
        size 32
        tap shield@other
        button wrist
        at left 268 164
        tap wrist
        button crouch
        at right 314 188
        size 24
        tap crouch
        stays yes
        button hip
        at left 206 222
        size 24
        tap hip
        """,
        """
        name Sport
        icon \uD83C\uDFBE
        about Rackets, clubs, balls and rods. Hold any of them for a harder stroke. Racket: swipe for backhand, smash and serve.
        put rightStick right 322 70
        scale rightStick 0.8
        put rightClick right 322 132
        button stroke
        at right 226 84
        size 46
        name Racket
        icon \uD83C\uDFBE
        tap forehand
        left forehand
        right backhand
        down smash
        up serve
        button basket
        at right 158 140
        size 24
        tap basket
        button underarm
        at right 250 156
        size 25
        tap underarm
        button toss
        at right 206 196
        size 25
        tap toss
        button dart
        at right 268 212
        size 24
        tap dart
        button disc
        at right 314 188
        size 24
        tap disc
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
        at left 206 222
        size 24
        tap cast
        button reel
        at left 176 282
        size 24
        tap reel
        button rod
        at left 110 298
        size 24
        tap rod_up
        """,
        """
        name Climbing
        icon \uD83E\uDDD7
        about Grab reaches out to what you look at and holds on; drag to pull yourself along.
        climbs yes
        button climb
        at right 158 124
        size 28
        tap climb
        button pullup
        at right 270 128
        tap pull_up
        button crouch
        at right 290 64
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
        """,
        """
        name Driving & flying
        icon \uD83D\uDE97
        about Tap Wheel or Stick to take hold of it, then steer with the left stick or by tilting the phone.
        tilt yes
        lean 0
        button wheel
        at left 280 96
        size 34
        tap wheel
        stays yes
        button stick
        at right 158 124
        size 27
        tap flight
        stays yes
        button back
        at right 270 128
        tap look_back
        button lever
        at right 290 64
        tap lever
        button reach
        at left 268 170
        tap reach@left
        button poke
        at right 214 194
        tap poke
        """,
        """
        name Hang out
        icon \uD83D\uDC4B
        about Say it with your hands: wave, point, clap, dance.
        button crouch
        at right 158 124
        size 25
        tap crouch
        stays yes
        button wave
        at right 270 128
        tap wave
        button thumb
        at right 290 64
        tap thumb
        button clap
        at right 214 194
        tap clap
        button dance
        at right 276 192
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
        at left 206 222
        size 24
        tap fist_bump
        button hands
        at left 268 212
        size 24
        tap shake_hands
        button nod
        at left 176 282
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
        """,
        """
        name Adventure
        icon \uD83E\uDDED
        about Puzzles, simulators and survival: reach for things, use them, and carry them on your body.
        button reach
        at right 158 124
        size 28
        tap reach
        button crouch
        at right 270 128
        size 25
        tap crouch
        stays yes
        button floor
        at right 290 64
        tap floor
        button poke
        at right 214 194
        tap poke
        button use
        at right 276 200
        size 24
        tap lever
        button mouth
        at right 190 262
        size 24
        name Food
        tap mouth
        up drink
        button holsters
        at left 272 96
        size 38
        name Holsters
        tap hip
        up shoulder
        left chest
        right hip
        down belt
        button wrist
        at left 206 222
        size 24
        tap wrist
        button key
        at left 268 170
        tap turn_key
        """};
    private static final String[] IDS = {STANDARD, "shooter", "gallery", "rhythm", "gorilla", "boxing", "swords", "bow", "magic", "sport", "climbing", "driving", "social", "adventure"};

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
        String word = Profile.id(name.replace(' ', '-')).replaceAll("^(.{34}).*", "$1");  // room for a number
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

    static Profile of(File appData, Game game) { return of(appData, game.name, game.label, game.arms); }
    static Profile of(File appData, String game, String label, boolean arms) {
        String id = choice(appData, game);
        Profile out = get(appData, id != null ? id : guess(game, label, arms));
        if (!out.builtIn) return out;
        // Which button drops the empty magazine is each game's own.
        if (ejectsByA(game)) for (Profile.Pad pad : out.pads) for (Profile.Action action : pad.does.values())
            if (action.toString().startsWith("upper 100 > reload")) action.steps.set(0, Profile.Step.read("lower 100"));
        if (out.id.equals("gallery") && oneGun(game)) out.choose(Profile.ONE, 1);
        return out;
    }

    // --- What some games are known to want ---------------------------------------------------
    private static boolean starts(String game, String... with) {
        for (String one : with) if (game.toLowerCase(Locale.ROOT).startsWith(one)) return true;
        return false;
    }
    private static boolean ejectsByA(String game) { return starts(game, "com.xrealgames.", "com.cmgames.intotheradius", "com.sdi.twd", "com.trianglefactory.breachers"); }
    private static boolean oneGun(String game) { return starts(game, "com.cloudheadgames.pistolwhip"); }
    /** Whether it takes magazines and pins with the grip: most take small things with the trigger. */
    static boolean smallByGrip(String game) { return starts(game, "com.armature.vr4", "com.cmgames.intotheradius", "com.bigboxvr.populationone", "com.sdi.twd", "com.cavemanstudio.contractors"); }
    /** Degrees that the beam its menus are clicked with stands above where the hand points: Beat Saber's goes along the blade. */
    static float beam(String game) { return starts(game, "com.beatgames.beatsaber") ? 40 : 0; }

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
        // Names that say something else than they mean.
        {"shooter", "laser tag", "lasertag"},
        {"adventure", "mechanic simulator", "job simulator", "vacation simulator", "cooking simulator", "wash simulator", "monkey island", "puzzle box"},
        {"swords", "assassin s creed", "jkxr", "jedi", "vader"},
        {"boxing", "power beats", "powerbeats", "fit xr", "kung fu", "litesport", "liteboxer"},
        {"gorilla", "gorilla", "gorillas", "gorila", "gtag", "monke", "monkes", "monkey", "monkeys", "monkies", "ape", "apes", "chimp", "chimps", "capuchin", "baboon", "orangutan",
            "bonobo", "gibbon", "siamang", "tamarin", "primate", "primates", "primal", "tag", "tagger", "taggers", "yeeps", "animal company", "big scary", "penguin paradise"},
        {"gallery", "pistol whip", "audica", "shooting gallery", "space pirate trainer", "duck season", "carnival shooter", "aim trainer"},
        {"rhythm", "beat", "beats", "saber", "beatsaber", "synth", "rhythm", "ragnarock", "ohshape", "drum", "drums", "taiko", "paradiddle", "audio trip", "audioshield",
            "dance", "song beater", "samba", "supernatural", "fruit ninja", "space channel"},
        {"boxing", "boxing", "boxer", "box vr", "creed", "knockout", "boxvr", "fitxr", "bodycombat", "thrill of the fight", "punch", "punching", "fists", "fight night", "fight club", "fist fight", "street fight"},
        {"bow", "archery", "archer", "archers", "arrow", "arrows", "bow", "bows", "in death", "elven assassin", "quiver", "qui vr", "holopoint", "sacralith"},
        {"climbing", "climb", "climbing", "climber", "climbey", "everest", "mountain climb", "mountaineer", "parkour", "stride"},
        {"sport", "tennis", "golf", "pong", "bowling", "bowl", "basketball", "hoops", "baseball", "home run", "cricket", "badminton", "racket", "racquet", "gym class",
            "disc", "darts", "dart", "cornhole", "fishing", "volleyball", "hockey", "football", "soccer", "sports", "sport", "billiards", "pickleball", "pickle", "pool",
            "skeeball", "carnival", "nfl", "mlb"},
        {"driving", "race", "racing", "racer", "kart", "karts", "drive", "driver", "driven", "driving", "car", "cars", "rally", "speedway", "nitro", "grid legends",
            "dash dash", "flight", "flying", "pilot", "plane", "planes", "warplanes", "ultrawings", "airplane", "helicopter", "truck", "motorbike", "moto", "coaster"},
        {"magic", "wizard", "wizards", "magic", "mage", "spell", "spells", "sorcerer", "witch"},
        {"shooter", "shooter", "shoot", "shooting", "gun", "guns", "gunfight", "pistol", "sniper", "rifle", "war", "warfare", "weapon", "weapons", "bullet", "bullets",
            "zombie", "zombies", "zombieland", "soldier", "sheriff", "western", "commando", "onward", "pavlov", "contractors", "superhot", "robo recall",
            "arizona sunshine", "resident evil", "saints sinners", "walking dead", "medal of honor", "population one", "breachers", "ghosts of tabor", "tabor", "exfil",
            "hyper dash", "zero caliber", "into the radius", "drop dead", "blaston", "vail", "espire", "crisis brigade", "larcenauts", "fracked", "metro",
            "death horizon", "rogue incursion", "after the fall", "alvo", "crossfire", "operation", "sierra squad", "quake", "doom", "lambda 1vr", "half life",
            "wolfenstein", "rtcwquest", "paintball", "bonelab", "galaxy s edge", "tea for god"},
        {"swords", "sword", "swords", "blade", "blades", "samurai", "ninja", "knight", "knights", "gladiator", "sorcery", "battle talent", "until you fall", "gorn",
            "hellsweeper", "broken edge", "dungeons", "dungeon", "swordsman", "viking", "katana", "asgard", "wrath", "warrior", "behemoth", "legendary tales",
            "sairento"},
        {"social", "vrchat", "rec room", "recroom", "horizon", "chat", "hangout", "party", "meeting", "social"},
        {"adventure", "simulator", "escape", "expect you to die", "red matter", "green hell", "survival", "puzzle", "puzzling", "myst", "cook", "cooking", "kitchen",
            "chef", "craft", "horror", "detective", "mystery", "township tale", "song in the smoke", "room vr", "cosmonious", "cubism"},
    };

    static String guess(Game game) { return guess(game.name, game.label, game.arms); }
    /** The built-in profile for a game that nobody chose one for. */
    static String guess(String game, String label, boolean arms) {
        String name = words(label), id = words(game);
        if (arms || id.replace(" ", "").contains("gorilla")) return "gorilla";  // its many fan games, whatever they are called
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
