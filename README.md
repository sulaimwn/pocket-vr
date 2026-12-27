![Pocket VR: play your standalone VR games flat on your phone](docs/images/cover.png)

# Pocket VR

Pocket VR is an Android app that opens standalone VR games (Quest APKs) you already have and shows them on your phone's normal screen, with touch controls instead of a headset and controllers. The game opens inside Pocket VR. Its file isn't changed and nothing else gets installed.

**[Download the latest APK](https://github.com/sulaimwn/pocket-vr/releases/latest)** · [What works](#what-works) · [Controls](#controls) · [Build it](#build-it-yourself) · [How it works](docs/how-it-works.md)

> [!NOTE]
> This is an early version. More than 60 free games open on the test phone, but most were only checked as far as their first pictures. Speed on real phones is mostly untested. Some games will crash or feel awkward without real hands.

| | |
|---|---|
| ![Extreme Tux Racer in Pocket VR](docs/images/tux-racer.jpg) | ![WashingVR in Pocket VR](docs/images/washingvr.jpg) |
| Extreme Tux Racer | WashingVR, a rhythm game |
| ![Satori House in Pocket VR's made-up living room](docs/images/satori-house.jpg) | ![Vertigo Maze in Pocket VR](docs/images/vertigo-maze.jpg) |
| Satori House, a mixed reality game in the made-up living room | Vertigo Maze |

## Install

You need a 64-bit ARM phone with Android 10 or newer and OpenGL ES 3.1. Each version is tested automatically on emulators with Android 11, 14, 16 and 17, and on a real ARM processor.

1. Download `pocket-vr.apk` from the [latest release](https://github.com/sulaimwn/pocket-vr/releases/latest) and open it on your phone. Android asks you to allow installs from your browser or file manager.
2. Tap **Add game** and pick the APK of a VR game you have. If it came as several files, pick all of them together, or the `.apks`, `.xapk` or `.zip` they are in. No game yet? **Try the demo first** opens a small scene of our own.
3. Tap the game's tile. The first start can take a minute.

Some games come with a separate data file (`.obb`) or need level files. Tap **⋮** on the game, then **Data files**, and pick the files, a zip or a whole folder.

To update, install the new APK over the old one. Pocket VR keeps its own copy of each game, so removing a game or uninstalling the app also deletes the saves inside it.

<p>
<img src="docs/images/first-start.png" width="240" alt="Pocket VR's first screen, with buttons to add a game or try the demo">
<img src="docs/images/library.png" width="240" alt="Pocket VR's library with six games">
</p>

## What works

| Kind of game | State |
|---|---|
| OpenXR games, and older ones made for VrApi | Open |
| Unity, Unreal, Godot, native, .NET and WebXR games | Open |
| 32-bit games | Open, through a built-in translator |
| Mixed reality games | Open in a made-up living room, since a phone can't show your room the way a headset does |
| Gear VR and Oculus Go games | Open with one simple remote |
| Games made for bare hands | Open; the buttons bend the fingers |
| Games that use Meta's friends or rankings | Open without them |
| Games split into several APKs | Open; pick all of their files together, or the `.apks`, `.xapk` or `.zip` they came in |
| Free remakes of old games | Open with their own set-up screen, which asks for the disc or files you have |
| Games with a mod in them made with [Frida](https://frida.re) | Open, and the mod works, if its Frida knows your phone's Android |

Not every game of these kinds opens or plays well yet.

Not working:

- **Games that insist on Meta's purchase check.** Pocket VR never answers that check with a yes, so these games close, and the app tells you why.
- Games whose maker blocks opening them inside another app, and all that are made with Unity's edition for China, which does so by itself.
- Multiplayer that needs a Meta login.
- 32-bit games that only use Vulkan or that are split into several APKs, and apps that need the headset's own cameras, eye tracking or depth sensing.

The free games used for testing, with links to their makers' releases, are in [`tests/games.json`](tests/games.json) and [`tests/scout.json`](tests/scout.json).

## Controls

Every game gets touch controls made for its kind. Pocket VR picks a **control profile** by the game's name, and for the many games that move like Gorilla Tag by what is in their code. You can choose another one, change it, or make your own.

| Profile | What it gives you |
|---|---|
| 🎮 **Standard** | Both sticks and every button of two VR controllers |
| 🔫 **Shooter** | RT under your thumb. Aim down the sights, reload, hold with both hands, crouch, lean round corners, holsters on your body |
| 🎯 **Shooting gallery** | Touch a target: the gun on that side points at it and fires |
| 🎵 **Beat & rhythm** | A blade under each thumb. Swipe the way the arrow points, tilt the phone to dodge |
| 🦍 **Gorilla** | The left stick runs on your arms. One big button leaps, jumps, kicks off walls and stops. Climb trees and gaps, haul yourself over ledges, swing from branches, swim |
| 🥊 **Boxing** | A big button for each fist: tap to jab, swipe to hook, up for an uppercut, down for the body. Block, duck, weave |
| ⚔️ **Swords** | Swipe to cut that way, tap to stab, hold for a blow from above. Parry, shield, holsters |
| 🏹 **Bow & arrow**, ✨ **Magic**, 🎾 **Sport**, 🧗 **Climbing**, 🚗 **Driving & flying**, 👋 **Hang out**, 🧭 **Adventure** | The moves those games ask for |

![The buttons of four profiles: Shooter, Gorilla, Boxing and Swords](docs/images/profiles.jpg)

### Make your own buttons

![The button maker: groups of moves, and a figure that reloads a gun](docs/images/button-maker.jpg)

In a game, tap **⚙** and then **Edit buttons**. Or tap **⚙** in the library to make a profile for as many games as you like. There a little figure shows what each button does.

- **More than 120 things to choose from:** crouch, lie down, lean, reload, pull a rifle from your back, hook, uppercut, throw a grenade, swing a golf club, cast a fireball, wave, dance, and every button of the controllers.
- **One button, up to six things:** a tap, a long press, and swipes in four directions.
- **Several in a row**, one after the other, by a single tap.
- **Record your own move:** do it once with the controls, and a button does it again.
- **Other triggers:** the volume keys, a gamepad's D-pad, or shaking the phone.
- **Send a profile** to a friend as text. They tap **Paste one**.

Ready-made profiles are never changed. Editing one in a game makes a copy for that game. Editing one of your own changes it for every game you play with it.

### Looking, pointing, holding

- **Drag** on an empty part of the screen to look around. **Tap** to point at something and select it.
- **LG** and **RG** close a hand. A short tap keeps it closed until you tap again.
- **Look** at the top switches to moving the hands with your fingers.
- **Hold a throw, a bow or a swing** to build up strength, drag to aim, let go. Slide to the **✕** to take it back.
- **An empty hand does what needs one.** With a gun in your right hand, the left one opens the door, waves or throws the grenade.
- **Crouch:** tap to stay down, tap again to get up, or hold it.

For climbing and moving by hand, hold **Grab**: the arm stretches out to where you look until the game says it touched something, and holds on. Drag while holding to pull yourself along. Tap to poke.

The **⚙** menu has settings that each game keeps for itself: look speed, turning by moving the phone (always, or only while you aim), field of view, height, how low you crouch, your better hand, throw strength, button size, frame rate and resolution.

**Gamepads** work too: the right stick looks around, L1 and R1 grip, L2 and R2 are the triggers, and Select opens the menu.

How it all works, and the format of a profile: [docs/controls.md](docs/controls.md).

## If a game fails

After a crash, the app shows a card with **Details** and **Send the report**. [Open an issue](https://github.com/sulaimwn/pocket-vr/issues/new) with the game's name and version, your phone and Android version, and what happened. Please never attach a game's files.

Issues are public, so look through a report before you share it. It holds your phone's model and what the games you opened wrote to the log, which can include account names or sign-in data. Leave out the packed block that starts with `--- crash notes` unless someone asks for it: it can hold bits of the game's memory.

## Build it yourself

You need Linux or WSL, JDK 21, and an Android SDK in `ANDROID_HOME` with `platforms;android-36`, `build-tools;36.0.0` and `ndk;27.3.13750724`.

```sh
sudo apt-get install -y git curl zip python3 cmake ninja-build openjdk-21-jdk-headless
git clone https://github.com/sulaimwn/pocket-vr && cd pocket-vr

# The translator for 32-bit games. Skip this step, and TRANSLATOR below, if you don't need it.
C=$(sed -n 's/^  TRANSLATOR_COMMIT: //p' .github/workflows/build.yml)
mkdir -p translators/arm64-v8a
curl -fsSL https://github.com/sulaimwn/pocket-vr/releases/download/translator-$C/translator-arm64-v8a.tar.gz | tar xz -C translators/arm64-v8a

TRANSLATOR=$PWD/translators/arm64-v8a bash tools/build.sh   # makes out/pocket-vr.apk
```

Your build is signed with a key of your own, so Android won't install it over a released version. GitHub's automatic builds run only in this repository, because copies don't have its key.

## Bring your own games

Pocket VR comes with no games, has no store and downloads none. Use it only with games you are allowed to use. It doesn't get around purchase checks or copy protection, and it contains none of Meta's libraries.

**Open only APKs you trust.** Games in Pocket VR share its permissions, and one game can read and change the files and saves of the others. Pocket VR has no network code of its own; it has the internet permission because games may need it. The microphone, nearby devices (Bluetooth, and Wi-Fi from Android 13 on) and access to all files are asked for only when a game wants them, but a yes then counts for every game in the app.

Pocket VR is an independent project. It is not made, endorsed or supported by Meta. Quest, Oculus, Gear VR and the names of games belong to their owners.

## Licence and thanks

Pocket VR is free software under the [GNU General Public License, version 3 or later](LICENSE). This also covers all earlier commits.

- Pocket VR grew out of [Venture](https://github.com/Villagers654/Venture) (GPL-3.0-or-later) and uses some of its files. Thank you to its contributors. The translator for 32-bit games is built from [our fork of it](https://github.com/sulaimwn/Venture). [Where every part comes from](docs/provenance.md).
- [OpenXR](https://www.khronos.org/openxr/) headers by the Khronos Group.
- The games in the pictures belong to their makers: [Neverball VR](https://github.com/SgtBilko76/Neverball-and-Neverputt-VR), [Extreme Tux Racer VR](https://github.com/SgtBilko76/ExtremeTuxRacer-VR), [WashingVR](https://github.com/aiexr/WashingVR), [Satori House](https://github.com/Malcolmnixon/SatoriHouse) and [Vertigo Maze](https://github.com/Malcolmnixon/VertigoMaze).
