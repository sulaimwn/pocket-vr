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

![Nine moves in ten moments each, as the rig plays them](images/moves.jpg)

A table is a list of points a few tenths of a second apart: where the palm is, where the hand points, and
whether grip and trigger are open or closed from there on. Lengths are metres, measured by a hand's own side
(`x` out to that side, `y` up, `z` back), so one table does for both hands. Between the points runs a smooth
curve. At a point with `passes` the hand goes on at speed; at any other it comes to rest. `even` makes the way to
a point a straight line at one speed.

What a point is measured from (`Anchor`) matters most:

| Anchor | For |
|---|---|
| `view` | what is aimed: it turns with the look |
| `body` | what hangs on the player: it stays there when they look down, because the eyes turn about a neck |
| `ground` | the floor ahead of the player, as far off as they looked when the move began, but 0.3 to 0.7 m: what an arm reaches |
| `partner` | the other hand, along where it points: magazines, slides, fore-ends |
| `sights` | the eye, as far below as a gun's sights are above the hand |
| `rest` | back to where the hand waits |

`waits` is the point where a held button holds the move, `repeats` the point it goes back to instead,
`least` how long it stays there at least, `charge` how many seconds of holding make it full speed, `strikes`
that it goes where the player looked when they let go. Blades also have `cuts`, the way of their edge.

A few moves have code of their own, because their way depends on more than time: throw, block, bow, wheel and
flight stick in `Rig::perform`; slash, leap, launch and jump make their points when they begin. Crouching, lying
and turning round are the body's.

**One move after another.** A hand that is about to throw something, or to put it away, does that first:
`Rig::busy` says how long, and `Acts` waits. What a hand was holding still for (aiming, a wheel) goes on when
the other thing is done (`under_`). In a combo the next step begins when the blow before has landed (`Rig::goes`).
Moves of the head add up, so who is ducked and strikes stays low.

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

## Moving by the arms

Hundreds of games move as Gorilla Tag does, by the script its makers published. There is no button for walking
in them: a hand that touches the ground stays there, and the player goes the other way. What follows from it:

- **A push must be long, straight and at one speed.** The player flies on with 1.1 times the mean speed of the
  last eight pictures, 6.5 m/s at most. A smoothed movement is slow at its end, and that is what would count.
- **A hand is set down slowly.** Whatever speed it has when it touches throws the player off. With nothing to do
  the hands stand on the ground beside the player (`kStand`), 0.7 m below the eyes, where turning does not
  move anyone.
- **Both hands count by their mean**, so a leap needs both at the same time.

The left stick runs with a stroke of its own for running and one for walking (`kRun`, `kWalk`). Leap, Launch and
Jump are made from where the hands are and where the player looks: 40 degrees up, and more the higher they
look. Trees are climbed by squeezing with both hands, gaps by pressing outwards, ledges by both hands over
the edge and down. `tests/rig_test.cpp` has a small player who moves by these rules (`Ape`) and checks that they
run, stop, leap and jump.

## Profiles

Which one a game gets by itself is guessed from its name (`Profiles.guess`), and from its code if it has the
names of that script in it (`Importer.movesByArms`, kept with the game). The player's choice is in
`files/controls/games`, their own profiles in `files/controls/<id>.txt`. What they change in a game's ⚙ menu
counts for that game alone, as long as it is played with that profile (`PhoneSettings`). A ready-made profile is
never changed: editing one in a game makes "Shooter for *that game*". One of the player's own is changed for all
games that are played with it.

A profile is text, one thing a line, so that players can send each other theirs. It begins with the line
`Pocket VR controls 1`. All lines after a `button` line belong to that button, also behind an empty line, so what is
about the whole profile stands before the first one. What comes from others is only ever read as this: unknown
lines are left out, numbers are kept within reason.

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
tap upper 100 > reload
up rack
key volume_up
```

**How hands and sticks behave.** Of the words the first is the usual one. The usual numbers are focus 4, crouch 0.6,
lean 0.35, arm 0, slow 0.5 and blade 45.

| Line | Ways |
|---|---|
| `start` | `look`, `hands`: whether a finger on the empty screen turns the view or holds a hand |
| `finger` | what that finger does with the hand: `hand` moves it, `blade` moves the tip of a blade, `swing` one whole swing a swipe, `spin` a swing that goes on until it hits, `gun` points and fires |
| `stance` | how hands rest: `relaxed`, `guard`, `blades`, `gun` |
| `grips` | `tap` (a tap keeps them closed), `hold` |
| `one` | `no`, `yes`: the whole screen moves the better hand, for games with one gun or one racket |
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
`options`, the ⚙, is always there. A hidden grip shows while something is in that hand, until a tap opens it.

**Places** are `left`, `right` or `middle` and dp from there and from the bottom (less than 0: from the top), or
`free` and two parts of the screen, 0 to 1 from the left and from the top. `at` is the button's middle and `size` the
distance from there to its edge in dp (14 to 90, usually 26). A small screen shrinks everything together. A button without `at` goes where
there is room.

**A button** has up to six gestures: `tap`, `hold`, `up`, `down`, `left` and `right`. `swipe` stands for every way that
has none of its own. Each does one thing or several with `>` between them, and a number of milliseconds for one
that would otherwise last. Without a `hold`, a long press does what the tap does, if that can last. `@left`,
`@right`, `@other` or `@turns` after a word picks the hand; without it, the one that holds something does it, or for
things that need an empty hand the other one (`Acts.handOf`). `upper` and `lower` are the two buttons of the
controller in that hand: B and A on the right, Y and X on the left. `stays yes` keeps it on until the next tap, `always yes`
shows it also without Moves, `key` is one of `volume_up volume_down dpad_up dpad_down dpad_left dpad_right shake`.

A recording is `tape <name> <data>` and is used as `tap tape:<name>` (`Tape.java`). Whatever it leaves pressed or
begun is ended with it; only a hand that was closed at its end stays closed.

## Strokes and shots

Two ways of playing need no buttons at all:

- **`finger spin` and `swing`** (rhythm games). Each half of the screen is one blade. A swipe of 16 dp starts a
  swing of 240 degrees that way, and *where* it begins picks the lane: the thumb's resting place is between the
  hand's own two lanes. Bad cuts come from blades that turn too little, so the finger only says when, where and
  which way. With `spin` the blade goes round until the game makes the controller vibrate while it points ahead;
  if nothing is hit, until the finger is gone. The app cannot know whether a song plays: a tap cuts downwards if
  the last swipe was less than three seconds ago, otherwise it clicks.
- **`finger gun`** (shooting galleries). A touch puts that hand on the line to what was touched, at once, and
  pulls the trigger 45 ms later.

## Trying it without a phone

- `tests/rig_test.cpp`: the rig and every move, on any computer (`.github/workflows/build.yml` has the line).
- `tests/ProfileTest.java`: every profile as text, every layout on eight sizes of screen, every guess.
- `tests/touch/run.sh`: fingers on the app's real controls and button maker. A stand-in for the little of Android
  they need (`android.txt`) runs on any Java, and the real rig is a program beside it (`rig.cpp`). It plays scenes
  (steer with the thumb while the phone is tilted, throw and then reach to the hip) and four thousand rounds of
  random fingers, after which nothing may be left pressed.
- `tests/open_test.py ... --games screens`: the settings and the button maker on an emulator, with pictures.
