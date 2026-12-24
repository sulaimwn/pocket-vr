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

You need a 64-bit ARM phone with Android 10 or newer and OpenGL ES 3.1. Each version is tested automatically on emulators with Android 11, 14 and 16.

1. Download `pocket-vr.apk` from the [latest release](https://github.com/sulaimwn/pocket-vr/releases/latest) and open it on your phone. Android asks you to allow installs from your browser or file manager.
2. Tap **Add game** and pick the APK of a VR game you have. No game yet? **Try the demo first** opens a small scene of our own.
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

Not every game of these kinds opens or plays well yet.

Not working:

- **Games that insist on Meta's purchase check.** Pocket VR never answers that check with a yes, so these games close, and the app tells you why.
- Games whose maker blocks opening them inside another app.
- Multiplayer that needs a Meta login.
- 32-bit games that only use Vulkan, games split into several APKs, and apps that need the headset's own cameras, eye tracking or depth sensing.

The free games used for testing, with links to their makers' releases, are in [`tests/games.json`](tests/games.json).

## Controls

The screen has two sticks and every button of a pair of VR controllers. Drag on an empty part of the screen to look around, and tap to point at something and select it. A **Look** button switches to moving the hands with your fingers.

For climbing and moving by hand:

- **Hold Grab** and the arm stretches out to where you look, until the game says it touched something. Then the hand holds on.
- **Drag while holding** to pull yourself along.
- **Tap** to poke what you tapped.
- In games where you run on your arms, the left stick swings them and **L3** jumps.

Gorilla-style games start this way. For others, open the game's menu (**⚙**), switch on **Reach, hold on and pull**, and set the left stick to **runs on the arms** if you want that too. Every game keeps its own settings.

The menu also has look speed, turning by moving the phone, field of view, height, frame rate, resolution, button size, and **Move controls** to put the buttons where you like them.

### Arm moves

Tap **Moves** at the top for buttons that move a whole arm:

| Button | What it does |
|---|---|
| **Throw** | Hold to draw the arm back, longer for a stronger throw. Let go to throw where you look, and the hand lets go of what it holds |
| **Slash** | Tap to swing to and fro, or swipe the button the way you want to cut |
| **Punch** | Left and right in turn. With something in one hand, that hand stabs |
| **Block** | Hold to keep both hands in front of your face |
| **Bow** | Hold to draw, let go to shoot |
| **Wrist** | Hold it and tilt the phone, or drag, to turn the hand. It turns back when you let go |

Drag on Throw, Block or Bow while you hold it to aim. The game's menu (**⚙**) has your main hand, throw strength, wrist speed, whether the bow first takes an arrow from your back, and which of the buttons you want.

**Gamepads** work too: the right stick looks around, L1 and R1 grip, L2 and R2 are the triggers, and Select opens the menu. Reaching with Grab and the arm moves are on the touch screen only.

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

**Open only APKs you trust.** Games in Pocket VR share its permissions, and one game can read and change the files and saves of the others. Pocket VR has no network code of its own; it has the internet permission because games may need it. Microphone, Bluetooth and access to all files are asked for only when a game wants them, but a yes then counts for every game in the app.

Pocket VR is an independent project. It is not made, endorsed or supported by Meta. Quest, Oculus, Gear VR and the names of games belong to their owners.

## Licence and thanks

Pocket VR is free software under the [GNU General Public License, version 3 or later](LICENSE). This also covers all earlier commits.

- Pocket VR grew out of [Venture](https://github.com/Villagers654/Venture) (GPL-3.0-or-later) and uses some of its files. Thank you to its contributors. The translator for 32-bit games is built from [our fork of it](https://github.com/sulaimwn/Venture). [Where every part comes from](docs/provenance.md).
- [OpenXR](https://www.khronos.org/openxr/) headers by the Khronos Group.
- The games in the pictures belong to their makers: [Neverball VR](https://github.com/SgtBilko76/Neverball-and-Neverputt-VR), [Extreme Tux Racer VR](https://github.com/SgtBilko76/ExtremeTuxRacer-VR), [WashingVR](https://github.com/aiexr/WashingVR), [Satori House](https://github.com/Malcolmnixon/SatoriHouse) and [Vertigo Maze](https://github.com/Malcolmnixon/VertigoMaze).
