# Controls: moves, buttons and profiles

How a finger on the screen becomes a body in a game, and where the numbers come from.

```
finger ─ PhoneControls ─ Acts ─ Body ─ PhoneRuntime (JNI) ─ Rig (rig.cpp) ─ the game
            │              │                                  │
            Layout         Profile, Doing                     moves.cpp
```

- **A move** is what hands and head do for a moment: a table in `app/cpp/phone/moves.cpp`, played by the rig.
- **A doing** (`Doing.java`) is anything a button can do: a move, one of the controllers' buttons, reaching, poking, turning.
- **A profile** (`Profile.java`) is a text that says which buttons there are, what they do and how hands and sticks behave.
  `Profiles.java` has the ready-made ones, finds the one for a game, and keeps the player's own.

The app's own screens show the same things without a game: `Figure` draws a second rig (`PhoneRuntime.tries`).

## Moves

![Nine moves in ten moments each, drawn from their tables](images/moves.jpg)

A table is a list of points a few tenths of a second apart: where the palm is, where the hand points, and
whether grip and trigger are open or closed from there on. Lengths are metres, measured by a hand's own side
(`x` out to that side, `y` up, `z` back), so one table does for both hands. Between the points runs a smooth
curve. At a point with `passes` the hand goes on at speed; at any other it comes to rest.

What a point is measured from (`Anchor`) matters most:

| Anchor | For |
|---|---|
| `view` | what is aimed: it turns with the look |
| `body` | what hangs on the player: it stays there when they look down, because the eyes turn about a neck |
| `ground` | the spot on the floor the player looked at |
| `partner` | the other hand, along where it points: magazines, slides, fore-ends |
| `sights` | the eye, as far below as a gun's sights are above the hand |
| `rest` | back to where the hand waits |

`waits` is the point where a held button holds the move, `repeats` the point it goes back to instead,
`least` how long it stays there at least, `charge` how many seconds of holding make it full speed, `strikes`
that it goes where the player looked when they let go. Blades also have `cuts`, the way of their edge.

A few moves have code of their own in `Rig::perform`, because their way depends on more than time: throw,
slash, block, bow, wheel, flight stick; crouching, lying and turning round are the body's.

**To add one:** a name in `enum class Move` (`moves.h`) and a row at the same place in `kMovements`; a line in
`Doing.java` with a name, an emoji and a sentence. `tests/ProfileTest.java` fails until both sides agree, and
`tests/rig_test.cpp` checks every table: no arm longer than an arm, no jump, everything given back at the end.

### Where the numbers come from

No commercial game says how it measures a punch. These numbers rest on what is public: the source of open
games and of the kits that most games are made with, developers' talks and help pages. Read there:

| What | From |
|---|---|
| Hips, chest, shoulders, belt, pouches: where they are and how near a hand must be | Doom3Quest, RTCWQuest, Lambda1VR, JKXR ([Team Beef](https://github.com/Team-Beef-Studios)), [goldeneye-vr](https://github.com/MrSco/goldeneye-vr), [Battlefield 3 VR](https://github.com/DanInDev/Battlefield-3-VR-The-Great-Destroyer), [CRONOS_UEVR](https://github.com/letmein-vr/CRONOS_UEVR), [Quake VR](https://github.com/vittorioromeo/quakevr) |
| Reloading, slides, bolts, a second hand on a gun | the same, and [UltimateXR](https://github.com/VRMADA/ultimatexr-unity) |
| How far and how fast a fist or a blade has to go | [BasSDK](https://github.com/KospY/BasSDK), a talk on Until You Fall (GDC 2020), [activeragdoll](https://github.com/adamhynek/activeragdoll), Quake VR (it lists measured human swings), OpenMW's VR branch, [Vivecraft](https://github.com/Vivecraft/VivecraftMod) |
| How a block must be cut in a rhythm game | [bs-cordl](https://github.com/QuestPackageManager/bs-cordl), [BeepSaber](https://github.com/NeoSpark314/BeepSaber), [ArcViewer](https://github.com/AllPoland/ArcViewer), Open Saber |
| Knobs, levers, doors, buttons, throws | [Unity's XR Interaction Toolkit](https://github.com/Unity-Technologies/XR-Interaction-Toolkit-Examples), [SteamVR's plugin](https://github.com/ValveSoftware/steamvr_unity_plugin), [VRExpansionPlugin](https://github.com/mordentral/VRExpansionPlugin), [Godot XR Tools](https://github.com/GodotVR/godot-xr-tools) |
| Moving by the arms | Another Axiom's published GorillaLocomotion |
| Where thumbs reach on a phone, how long a tap is, what emulators and shooters do with their buttons | published studies of thumb reach, and the layouts of Dolphin, PPSSPP and Winlator |

The ways between those points are our own, made so that they pass all of these at once and stay within what an
arm can do. They were checked by calculation and by eye, on the figure and in free games; not in every game
they are named after. Three rules came out of it that hold for nearly all games:

- **Arrive, wait a tenth of a second, then close.** Many games look for the hand ten times a second and only
  take a press that begins inside the place.
- **Hit at full speed, and go on.** A move that ends at its target arrives there at speed zero.
- **An even speed around the moment a hand opens.** Some games take the speed at that instant, others the
  mean of up to a quarter of a second.

## Profiles

Which one a game gets by itself is guessed from its name (`Profiles.guess`). The player's choice is in
`files/controls/games`, their own profiles in `files/controls/<id>.txt`. What they change in a game's ⚙ menu
counts for that game alone (`PhoneSettings`). A ready-made profile is never changed: editing one in a game
makes "Shooter for *that game*".

A profile is text, one thing a line, so that players can send each other theirs. What comes from others is
only ever read as this: unknown lines are left out, numbers are kept within reason.

```
Pocket VR controls 1
name My shooter
icon 🔫
about What it is for, in a sentence.
stance gun
crosshair yes
hide x y leftClick
put rightTrigger right 126 112
scale rightTrigger 1.1

button reload
name Reload
at right 204 138
size 32
tap b 100 > reload
up rack
key volume_up
```

**How hands and sticks behave.** The first of each is the usual one.

| Line | Ways |
|---|---|
| `start` | `look`, `hands`: whether a finger on the empty screen turns the view or holds a hand |
| `finger` | what that finger does with the hand: `hand` moves it, `blade` moves the tip of a blade, `swing` one whole swing a swipe, `spin` a swing that goes on until it hits, `gun` points and fires |
| `stance` | how hands rest: `relaxed`, `guard`, `blades`, `gun` |
| `grips` | `tap` (a tap keeps them closed), `hold` |
| `climbs` | `no`, `yes`: grips reach out, hold on and pull |
| `stick` | the left stick: `game`, `walks` through the room, runs on the `arms` |
| `small` | magazines and pins are taken as is `usual` for the game, with the `trigger`, with the `grip` |
| `crosshair`, `tilt` | `no`, `yes` |
| `pads` | the buttons are `shown`, or `hidden` until Moves is tapped |
| `focus` 1–50 | metres ahead where the lines of both hands meet |
| `crouch` 0.25–0.95 | height of the eyes, of the full height |
| `lean` 0–0.8 | metres |
| `arm` 0–1.5 | an arm's length in metres; 0: the player's reach |
| `slow` 0.1–1 | looking while aiming |
| `blade` −30–90 | degrees that a blade stands above where the hand points |

**The app's own controls** can be hidden (`hide`), moved (`put`) and resized (`scale`, 0.5–2.5): `leftStick
rightStick leftTrigger leftGrip rightTrigger rightGrip a b x y leftClick rightClick walk mode options menu moves`.

**Places** are `left`, `right` or `middle` and dp from there and from the bottom (less than 0: from the top), or
`free` and two parts of the screen. A small screen shrinks everything together. A button without `at` goes where
there is room.

**A button** has up to seven gestures: `tap`, `hold`, `up`, `down`, `left`, `right`, `swipe`. Each does one thing or
several with `>` between them, and a number of milliseconds for one that would otherwise last. `@left`,
`@right`, `@other` or `@turns` after a word picks the hand. `stays yes` keeps it on until the next tap, `always yes`
shows it also without Moves, `key` is one of `volume_up volume_down dpad_up dpad_down dpad_left dpad_right shake`.

A recording is `tape <name> <data>` and is used as `tap tape:<name>` (`Tape.java`).

## Strokes and shots

Two ways of playing need no buttons at all:

- **`finger spin` and `swing`** (rhythm games). Each half of the screen is one blade. A swipe of 16 dp starts a
  swing of 240 degrees that way, and *where* it begins picks the lane: the thumb's resting place is between the
  hand's own two lanes. Bad cuts come from blades that turn too little, so the finger only says when, where and
  which way. With `spin` the blade goes round until the game makes the controller vibrate. During a song a tap
  cuts, in menus it clicks.
- **`finger gun`** (shooting galleries). A touch puts that hand on the line to what was touched, at once, and
  pulls the trigger 45 ms later.

## Trying it without a phone

- `tests/rig_test.cpp`: the rig and every move, on any computer (`.github/workflows/build.yml` has the line).
- `tests/ProfileTest.java`: every profile as text, every layout on eight sizes of screen, every guess.
- `tests/open_test.py ... --games screens`: the settings and the button maker on an emulator, with pictures.
