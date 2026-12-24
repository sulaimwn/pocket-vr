// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/moves.h"

#include "phone/math.h"

namespace flat::phone {
namespace {
// Where the numbers are from: what games and the kits they are made with measure, as far as that is public (docs/controls.md).
using enum Anchor;
constexpr auto kOpen = Hold::open, kClosed = Hold::closed, kChange = Hold::change, kBegan = Hold::began;
constexpr XrVector3f kDown{0, -1, 0}, kUp{0, 1, 0};
constexpr Key back(float time, Hold grip = kBegan, Hold trigger = kBegan) { return {.time = time, .at = {}, .space = rest, .grip = grip, .trigger = trigger}; }

// --- Something from its place on the body, or back into it. Many games look for the hand only ten times a second, and
// take what is pressed inside: it waits a moment before it closes or opens there. ---
constexpr Key there(float time, XrVector3f at, XrVector3f to, Hold grip = kBegan) { return {.time = time, .at = at, .to = to, .space = body, .grip = grip}; }
constexpr Key past(float time, XrVector3f at, XrVector3f to, Hold grip = kBegan) { return {.time = time, .at = at, .to = to, .space = body, .passes = true, .grip = grip}; }
constexpr XrVector3f kAtHip{.22f, -.68f, .05f}, kToHip{0, -.9f, -.4f}, kAtOther{-.20f, -.68f, -.01f}, kToOther{-.3f, -.8f, -.5f}, kAtBelt{.03f, -.52f, -.10f}, kToBelt{-.1f, -.5f, -.85f};
constexpr XrVector3f kAtChest{.06f, -.33f, -.10f}, kToChest{-.4f, .1f, -.9f}, kAtShoulder{.13f, -.05f, .20f}, kToShoulder{0, .35f, .94f}, kAtFar{-.14f, -.05f, .17f}, kToFar{-.2f, .35f, .9f}, kAtBack{.10f, -.59f, .27f}, kToBack{-.4f, -.6f, .7f};
constexpr Key kHip[]{there(.20f, kAtHip, kToHip), there(.32f, kAtHip, kToHip, kChange), there(.42f, kAtHip, kToHip, kChange), back(.66f, kChange)};
constexpr Key kOtherHip[]{there(.24f, kAtOther, kToOther), there(.36f, kAtOther, kToOther, kChange), there(.46f, kAtOther, kToOther, kChange), back(.70f, kChange)};
constexpr Key kBelt[]{there(.20f, kAtBelt, kToBelt), there(.32f, kAtBelt, kToBelt, kChange), there(.42f, kAtBelt, kToBelt, kChange), back(.64f, kChange)};
constexpr Key kChest[]{there(.18f, kAtChest, kToChest), there(.30f, kAtChest, kToChest, kChange), there(.40f, kAtChest, kToChest, kChange), back(.60f, kChange)};
// Beside the head and behind the shoulder, pointing back: through the head no hand goes.
constexpr Key kShoulder[]{past(.14f, {.28f, .02f, -.08f}, {.1f, .8f, -.6f}), there(.28f, kAtShoulder, kToShoulder), there(.40f, kAtShoulder, kToShoulder, kChange), there(.50f, kAtShoulder, kToShoulder, kChange),
                          past(.64f, {.28f, .02f, -.08f}, {.1f, .8f, -.6f}, kChange), back(.86f, kChange)};
constexpr Key kOtherShoulder[]{past(.17f, {-.12f, .02f, -.20f}, {-.3f, .8f, -.5f}), there(.32f, kAtFar, kToFar), there(.44f, kAtFar, kToFar, kChange), there(.54f, kAtFar, kToFar, kChange),
                               past(.69f, {-.12f, .02f, -.20f}, {-.3f, .8f, -.5f}, kChange), back(.90f, kChange)};
constexpr Key kBack[]{past(.16f, {.34f, -.55f, .04f}, {0, -.8f, 0}), there(.30f, kAtBack, kToBack), there(.42f, kAtBack, kToBack, kChange), there(.52f, kAtBack, kToBack, kChange), past(.68f, {.34f, -.55f, .04f}, {0, -.8f, 0}, kChange), back(.90f, kChange)};
constexpr Key kFloor[]{{.time = .34f, .at = {.04f, .10f, 0}, .to = {0, -1, -.5f}, .space = ground}, {.time = .42f, .at = {.04f, .04f, 0}, .to = {0, -1, -.5f}, .space = ground},
                       {.time = .54f, .at = {.04f, .04f, 0}, .to = {0, -1, -.5f}, .space = ground, .grip = kChange}, {.time = .64f, .at = {.04f, .06f, 0}, .to = {0, -1, -.5f}, .space = ground, .grip = kChange}, back(.96f, kChange)};
constexpr HeadKey kStoops[]{{.time = .34f, .up = -.72f, .back = -.12f}, {.time = .64f, .up = -.72f, .back = -.12f}, {.time = .98f}};

// --- The head's own. It never rolls: on a flat screen that only makes sick. ---
constexpr HeadKey kLean[]{{.time = .15f, .side = 1, .up = -.07f}, {.time = .36f}};
constexpr HeadKey kDuck[]{{.time = .16f, .up = -.46f, .back = -.03f}, {.time = .36f}};
constexpr HeadKey kWeave[]{{.time = .10f, .side = -.45f, .up = -.20f, .passes = true}, {.time = .22f, .side = 0, .up = -.38f, .back = -.04f, .passes = true}, {.time = .36f, .side = .7f, .up = -.20f, .passes = true},
                           {.time = .50f, .side = .7f, .up = -.08f}, {.time = .75f}};
constexpr HeadKey kJump[]{{.time = .10f, .up = -.13f}, {.time = .20f, .up = .06f, .passes = true}, {.time = .34f, .up = .36f}, {.time = .48f, .up = .06f, .passes = true}, {.time = .56f, .up = -.10f}, {.time = .70f}};
constexpr HeadKey kNod[]{{.time = .15f, .pitch = -18}, {.time = .30f}, {.time = .45f}, {.time = .60f, .pitch = -18}, {.time = .75f}};
constexpr HeadKey kShakeHead[]{{.time = .13f, .yaw = 20}, {.time = .38f, .yaw = -20}, {.time = .63f, .yaw = 20}, {.time = .88f, .yaw = -20}, {.time = 1.13f, .yaw = 20}, {.time = 1.26f}};

// --- Guns. The other hand's places are along the gun: ahead of the main hand, under it and on top of it. ---
constexpr Key kAim[]{{.time = .13f, .at = {0, 0, -.42f}, .space = sights}};
constexpr Key kTwoHands[]{{.time = .18f, .at = {0, 0, -.30f}, .space = partner}, {.time = .26f, .at = {0, 0, -.30f}, .space = partner, .grip = kClosed}, {.time = .27f, .at = {0, 0, -.30f}, .space = partner}};
// A new magazine from its pouch, up into the gun, and a moment there: let go too soon, it falls. What is small is taken
// with the trigger in most games and with the grip in others (Key::small). Where the pouch is differs, too.
constexpr Key small(float time, XrVector3f at, XrVector3f to, Hold how, Anchor space = body) { return {.time = time, .at = at, .to = to, .space = space, .small = how}; }
constexpr XrVector3f kGunwards{0, 0, -1}, kPouch{.21f, -.60f, -.01f}, kToPouch{0, -.8f, -.6f}, kVest{.03f, -.50f, -.08f}, kToVest{0, -.5f, -.9f};
constexpr Key kReload[]{small(.20f, kPouch, kToPouch, kOpen), small(.31f, kPouch, kToPouch, kClosed), small(.41f, kPouch, kToPouch, kClosed), small(.64f, {0, -.24f, -.07f}, kGunwards, kClosed, partner), small(.82f, {0, -.08f, -.08f}, kGunwards, kClosed, partner),
                        small(.90f, {0, -.04f, -.08f}, kGunwards, kClosed, partner), small(1.16f, {0, -.04f, -.08f}, kGunwards, kOpen, partner), small(1.26f, {0, -.08f, -.08f}, kGunwards, kOpen, partner), back(1.50f)};
constexpr Key kReloadVest[]{small(.18f, kVest, kToVest, kOpen), small(.29f, kVest, kToVest, kClosed), small(.38f, kVest, kToVest, kClosed), small(.60f, {0, -.26f, -.07f}, kGunwards, kClosed, partner), small(.78f, {0, -.08f, -.08f}, kGunwards, kClosed, partner),
                            small(.86f, {0, -.04f, -.08f}, kGunwards, kClosed, partner), small(1.12f, {0, -.04f, -.08f}, kGunwards, kOpen, partner), small(1.22f, {0, -.08f, -.08f}, kGunwards, kOpen, partner), back(1.46f)};
// The gun itself goes to the belt, where some games fill it.
constexpr Key kGunToBelt[]{there(.22f, {.08f, -.45f, -.10f}, {0, -.5f, -.9f}), there(.45f, {.12f, -.62f, -.03f}, {0, -.9f, -.4f}), there(.92f, {.12f, -.62f, -.03f}, {0, -.9f, -.4f}), back(1.16f)};
constexpr Key slide(float time, float x, float y, float z, Hold grip) { return {.time = time, .at = {x, y, z}, .space = partner, .grip = grip}; }
constexpr Key kRack[]{slide(.16f, 0, .07f, .01f, kOpen), slide(.27f, 0, .07f, .01f, kClosed), slide(.44f, 0, .07f, .16f, kClosed), slide(.53f, 0, .07f, .16f, kOpen), back(.76f, kOpen)};
// The handle at the side of a rifle.
constexpr Key kBolt[]{slide(.18f, -.07f, .04f, -.17f, kOpen), slide(.29f, -.07f, .04f, -.17f, kClosed), slide(.46f, -.07f, .04f, -.02f, kClosed), slide(.55f, -.07f, .04f, -.02f, kOpen), back(.78f, kOpen)};
constexpr Key kPump[]{{.time = .14f, .at = {0, 0, -.32f}, .space = partner}, {.time = .24f, .at = {0, 0, -.32f}, .space = partner, .grip = kClosed}, {.time = .36f, .at = {0, 0, -.15f}, .space = partner, .grip = kClosed},
                      {.time = .48f, .at = {0, 0, -.32f}, .space = partner, .grip = kClosed}, {.time = .54f, .at = {0, 0, -.32f}, .space = partner}};
constexpr Key kTipDown[]{{.time = .08f, .at = {.15f, -.42f, -.25f}, .to = {0, -1, -.05f}, .space = body}, {.time = .20f, .at = {.15f, -.42f, -.25f}, .to = {0, -1, -.05f}, .space = body}, back(.32f)};
// A grenade from the chest, the other hand draws its pin, and over the head: thrown when the button is let go.
constexpr XrVector3f kStrap{.115f, -.30f, -.04f}, kUpright{0, .6f, -.8f};
constexpr Key kGrenade[]{small(.18f, kStrap, {0, .3f, -1}, kOpen), small(.29f, kStrap, {0, .3f, -1}, kClosed), small(.38f, kStrap, {0, .3f, -1}, kClosed), small(.56f, {.08f, -.20f, -.38f}, kUpright, kClosed), small(.82f, {.08f, -.20f, -.38f}, kUpright, kClosed),
                         small(1.02f, {.24f, 0, .22f}, {0, .5f, -1}, kClosed, view), {.time = 1.12f, .at = {.24f, .04f, .04f}, .to = {0, .4f, -1}, .passes = true, .small = kClosed}, {.time = 1.21f, .at = {.19f, .13f, -.50f}, .to = {0, .1f, -1}, .passes = true, .small = kOpen},
                         {.time = 1.26f, .at = {.15f, .14f, -.70f}, .to = {0, -.2f, -1}, .small = kOpen}, back(1.55f)};
constexpr Key kPin[]{{.time = .52f, .at = {0, -.16f, -.38f}, .space = body}, small(.62f, {0, -.16f, -.38f}, kGunwards, kClosed), small(.75f, {.16f, -.18f, -.34f}, kGunwards, kClosed), small(.82f, {.16f, -.18f, -.34f}, kGunwards, kOpen), back(1.02f)};
// Out of someone's hands: both up and down, one against the other.
constexpr Key kShakeOff[]{{.time = .10f, .at = {.20f, -.08f, -.40f}}, {.time = .22f, .at = {.20f, -.40f, -.40f}}, {.time = .34f, .at = {.20f, -.08f, -.40f}}, back(.50f)};
constexpr Key kShakeOff2[]{{.time = .10f, .at = {.20f, -.40f, -.40f}}, {.time = .22f, .at = {.20f, -.08f, -.40f}}, {.time = .34f, .at = {.20f, -.40f, -.40f}}, back(.50f)};

// --- Fists. Drawn back far enough to count, through the target at full speed, and beyond. The knuckles lead: a hook with
// a fist that still points ahead is worth a third. ---
constexpr Key kPunch[]{{.time = .11f, .at = {.25f, -.21f, -.05f}, .to = {0, .05f, -1}, .grip = kClosed}, {.time = .16f, .at = {.20f, -.18f, -.24f}, .to = {-.2f, .15f, -.97f}, .passes = true, .grip = kClosed},
                       {.time = .195f, .at = {.10f, -.12f, -.43f}, .to = {-.4f, .27f, -.87f}, .passes = true, .grip = kClosed}, {.time = .22f, .at = {.01f, -.06f, -.61f}, .to = {-.45f, .28f, -.85f}, .passes = true, .grip = kClosed},
                       {.time = .25f, .at = {-.01f, -.045f, -.69f}, .to = {-.45f, .28f, -.85f}, .grip = kClosed}, back(.44f)};
constexpr Key kJab[]{{.time = .07f, .at = {.17f, -.21f, -.18f}, .to = {0, .1f, -1}, .grip = kClosed}, {.time = .12f, .at = {.13f, -.16f, -.33f}, .to = {-.2f, .25f, -.95f}, .passes = true, .grip = kClosed},
                     {.time = .16f, .at = {.02f, -.06f, -.60f}, .to = {-.25f, .25f, -.93f}, .passes = true, .grip = kClosed}, {.time = .185f, .at = {0, -.04f, -.68f}, .to = {-.25f, .25f, -.93f}, .grip = kClosed}, back(.34f)};
constexpr Key kHook[]{{.time = .12f, .at = {.38f, -.18f, -.16f}, .to = {.2f, .05f, -.98f}, .grip = kClosed}, {.time = .18f, .at = {.42f, -.10f, -.36f}, .to = {-.1f, .2f, -.97f}, .passes = true, .grip = kClosed},
                      {.time = .22f, .at = {.26f, -.06f, -.53f}, .to = {-.72f, .1f, -.69f}, .passes = true, .grip = kClosed}, {.time = .25f, .at = {-.06f, -.06f, -.55f}, .to = {-1, 0, -.1f}, .passes = true, .grip = kClosed},
                      {.time = .30f, .at = {-.20f, -.09f, -.42f}, .to = {-.75f, -.1f, .65f}, .grip = kClosed}, back(.50f)};
constexpr Key kUppercut[]{{.time = .12f, .at = {.20f, -.52f, -.16f}, .to = {0, -.1f, -1}, .grip = kClosed}, {.time = .18f, .at = {.15f, -.46f, -.33f}, .to = {-.1f, .4f, -.91f}, .passes = true, .grip = kClosed},
                          {.time = .22f, .at = {.08f, -.28f, -.42f}, .to = {-.2f, .84f, -.5f}, .passes = true, .grip = kClosed}, {.time = .255f, .at = {.01f, 0, -.52f}, .to = {-.15f, .96f, -.25f}, .passes = true, .grip = kClosed},
                          {.time = .29f, .at = {.01f, .12f, -.47f}, .to = {0, 1, .1f}, .grip = kClosed}, back(.50f)};
constexpr Key kBodyBlow[]{{.time = .12f, .at = {.36f, -.38f, -.12f}, .to = {.2f, -.1f, -.97f}, .space = body, .grip = kClosed}, {.time = .18f, .at = {.40f, -.44f, -.32f}, .to = {-.1f, 0, -1}, .space = body, .passes = true, .grip = kClosed},
                          {.time = .22f, .at = {.25f, -.45f, -.50f}, .to = {-.72f, 0, -.69f}, .space = body, .passes = true, .grip = kClosed}, {.time = .25f, .at = {-.05f, -.43f, -.54f}, .to = {-1, .05f, -.1f}, .space = body, .passes = true, .grip = kClosed},
                          {.time = .30f, .at = {-.16f, -.42f, -.42f}, .to = {-.75f, .05f, .65f}, .space = body, .grip = kClosed}, back(.52f)};
constexpr HeadKey kDips[]{{.time = .18f, .up = -.10f, .back = -.03f}, {.time = .52f}};
constexpr Key kFlurry[]{{.time = .07f, .at = {.16f, -.19f, -.20f}, .to = {-.1f, .15f, -1}, .grip = kClosed}, {.time = .20f, .at = {.03f, -.07f, -.66f}, .to = {-.25f, .2f, -.93f}, .grip = kClosed},
                        {.time = .37f, .at = {.16f, -.19f, -.20f}, .to = {-.1f, .15f, -1}, .grip = kClosed}, back(.52f)};
constexpr Key kFlurry2[]{{.time = .07f, .at = {.09f, -.12f, -.46f}, .to = {-.2f, .2f, -.95f}, .grip = kClosed}, {.time = .22f, .at = {.16f, -.19f, -.20f}, .to = {-.1f, .15f, -1}, .grip = kClosed},
                         {.time = .345f, .at = {.03f, -.07f, -.66f}, .to = {-.25f, .2f, -.93f}, .grip = kClosed}, {.time = .37f, .at = {.09f, -.12f, -.46f}, .to = {-.2f, .2f, -.95f}, .grip = kClosed}, back(.52f)};

// --- Blades: `to` is where the blade points. It is straight ahead when it hits, its edge first. ---
constexpr Key kStab[]{{.time = .13f, .at = {.24f, -.28f, -.06f}, .to = {-.22f, .18f, -.96f}}, {.time = .18f, .at = {.19f, -.23f, -.28f}, .to = {-.22f, .18f, -.96f}, .passes = true},
                      {.time = .23f, .at = {.07f, -.14f, -.60f}, .to = {-.22f, .18f, -.96f}, .passes = true}, {.time = .26f, .at = {.05f, -.12f, -.69f}, .to = {-.22f, .18f, -.96f}}, {.time = .34f, .at = {.05f, -.12f, -.69f}, .to = {-.22f, .18f, -.96f}},
                      {.time = .50f, .at = {.22f, -.26f, -.14f}, .to = {-.22f, .18f, -.96f}}, back(.68f)};
constexpr Key kChop[]{{.time = .16f, .at = {.13f, .24f, -.10f}, .to = {0, .75f, .66f}}, {.time = .21f, .at = {.10f, .18f, -.36f}, .to = {0, .9f, -.44f}, .passes = true}, {.time = .26f, .at = {.06f, -.06f, -.58f}, .to = {0, .05f, -1}, .passes = true},
                      {.time = .31f, .at = {.05f, -.34f, -.50f}, .to = {0, -.65f, -.76f}, .passes = true}, {.time = .37f, .at = {.06f, -.50f, -.36f}, .to = {0, -.92f, -.4f}}, back(.64f)};
constexpr Key kSpin[]{{.time = .10f, .at = {.46f, -.24f, -.34f}, .to = {.7f, 0, -.7f}}, {.time = .58f, .at = {.46f, -.24f, -.34f}, .to = {.7f, 0, -.7f}}, back(.78f)};
constexpr HeadKey kWhirl[]{{.time = .08f, .yaw = -14}, {.time = .56f, .yaw = 360}};
// Level across the way of a blow from above.
constexpr Key kFend[]{{.time = .11f, .at = {.36f, .06f, -.42f}, .to = {-1, .08f, -.12f}}};
constexpr Key kShield[]{{.time = .10f, .at = {.04f, -.16f, -.38f}, .to = {-.2f, .1f, -.97f}}};

// --- Throws and strokes: drawn back while the button is held, the longer the faster they go then. Games take a hand's
// speed when it opens, or its mean of up to a sixth of a second before: it is even around that moment. ---
constexpr Key kUnderarm[]{{.time = .18f, .at = {.20f, -.55f, .10f}, .to = {0, -.4f, -.9f}, .space = body, .passes = true, .palm = kUp}, {.time = .36f, .at = {.20f, -.36f, .56f}, .to = {0, -.5f, -.87f}, .space = body, .palm = {0, .87f, -.5f}},
                          {.time = .50f, .at = {.20f, -.83f, .26f}, .to = {0, -.05f, -1}, .space = body, .passes = true, .palm = kUp}, {.time = .60f, .at = {.20f, -.86f, -.22f}, .to = {0, 0, -1}, .space = body, .passes = true, .palm = kUp, .grip = kOpen, .trigger = kOpen},
                          {.time = .63f, .at = {.20f, -.85f, -.37f}, .to = {0, .1f, -1}, .space = body, .passes = true, .palm = kUp, .grip = kOpen, .trigger = kOpen}, {.time = .80f, .at = {.18f, -.35f, -.56f}, .to = {0, .4f, -.9f}, .space = body, .grip = kOpen, .trigger = kOpen},
                          back(1.05f, kOpen, kOpen)};
constexpr HeadKey kBends[]{{.time = .36f, .up = -.35f, .back = -.10f}, {.time = .64f, .up = -.35f, .back = -.10f}, {.time = 1.05f}};
constexpr Key kToss[]{{.time = .26f, .at = {.22f, -.60f, .40f}, .to = {0, -.7f, -.7f}, .space = body}, {.time = .38f, .at = {.22f, -.80f, .20f}, .to = {0, -.6f, -.8f}, .space = body, .passes = true},
                      {.time = .45f, .at = {.22f, -.78f, -.05f}, .to = {0, -.3f, -.95f}, .space = body, .passes = true}, {.time = .53f, .at = {.21f, -.56f, -.33f}, .to = {0, .3f, -.95f}, .space = body, .passes = true, .grip = kOpen, .trigger = kOpen},
                      {.time = .57f, .at = {.21f, -.45f, -.46f}, .to = {0, .5f, -.87f}, .space = body, .grip = kOpen, .trigger = kOpen}, back(.90f, kOpen, kOpen)};
constexpr Key kDart[]{{.time = .13f, .at = {.10f, -.06f, -.16f}, .to = {0, .2f, -.98f}}, {.time = .18f, .at = {.10f, -.04f, -.23f}, .to = {0, .2f, -.98f}, .passes = true},
                      {.time = .23f, .at = {.10f, .01f, -.47f}, .to = {0, .1f, -1}, .passes = true, .grip = kOpen, .trigger = kOpen}, {.time = .26f, .at = {.10f, .03f, -.58f}, .to = {0, -.1f, -1}, .grip = kOpen, .trigger = kOpen}, back(.55f, kOpen, kOpen)};
constexpr Key kDisc[]{{.time = .25f, .at = {-.22f, -.36f, .12f}, .to = {-.91f, 0, .41f}, .space = body, .palm = kDown}, {.time = .35f, .at = {0, -.34f, -.02f}, .to = {-.91f, 0, .41f}, .space = body, .passes = true, .palm = kDown},
                      {.time = .45f, .at = {.06f, -.30f, -.60f}, .to = {.45f, 0, -.89f}, .space = body, .passes = true, .palm = kDown, .grip = kOpen, .trigger = kOpen}, {.time = .48f, .at = {.08f, -.29f, -.70f}, .to = {.7f, 0, -.71f}, .space = body, .palm = kDown, .grip = kOpen, .trigger = kOpen},
                      back(.85f, kOpen, kOpen)};
// A racket meets the ball with its face, which is where the palm is.
constexpr XrVector3f kFore{.74f, -.68f, 0}, kBackh{-.74f, -.68f, 0}, kAhead{0, 0, -1}, kBehind{0, 0, 1};
constexpr Key kForehand[]{{.time = .14f, .at = {.30f, -.72f, -.05f}, .to = kFore, .space = body, .palm = kAhead}, {.time = .22f, .at = {.30f, -.68f, -.20f}, .to = kFore, .space = body, .passes = true, .palm = kAhead},
                          {.time = .34f, .at = {.28f, -.52f, -.65f}, .to = kFore, .space = body, .passes = true, .palm = kAhead}, {.time = .44f, .at = {.20f, -.44f, -.75f}, .to = kFore, .space = body, .palm = kAhead}, back(.80f)};
constexpr Key kBackhand[]{{.time = .14f, .at = {-.06f, -.72f, -.05f}, .to = kBackh, .space = body, .palm = kBehind}, {.time = .22f, .at = {-.06f, -.68f, -.20f}, .to = kBackh, .space = body, .passes = true, .palm = kBehind},
                          {.time = .34f, .at = {-.03f, -.52f, -.65f}, .to = kBackh, .space = body, .passes = true, .palm = kBehind}, {.time = .44f, .at = {.05f, -.44f, -.75f}, .to = kBackh, .space = body, .palm = kBehind}, back(.80f)};
constexpr XrVector3f kOver{1, .05f, -.02f}, kOverPalm{0, -.34f, -.94f};
constexpr Key kSmash[]{{.time = .16f, .at = {.26f, .12f, .10f}, .to = kOver, .space = body, .palm = kOverPalm}, {.time = .24f, .at = {.26f, .10f, -.08f}, .to = kOver, .space = body, .passes = true, .palm = kOverPalm},
                       {.time = .33f, .at = {.22f, -.08f, -.60f}, .to = kOver, .space = body, .passes = true, .palm = kOverPalm}, {.time = .44f, .at = {.10f, -.35f, -.68f}, .to = kOver, .space = body, .palm = kOverPalm}, back(.80f)};
// The other hand throws the ball up, and the racket is there when it comes down.
constexpr Key kServe[]{{.time = .25f, .at = {.06f, -.55f, .05f}, .to = kFore, .space = body, .palm = kAhead}, {.time = .86f, .at = {.06f, -.55f, .05f}, .to = kFore, .space = body, .palm = kAhead},
                       {.time = .92f, .at = {.06f, -.53f, -.10f}, .to = kFore, .space = body, .passes = true, .palm = kAhead}, {.time = 1.0f, .at = {.06f, -.53f, -.38f}, .to = kFore, .space = body, .passes = true, .palm = kAhead},
                       {.time = 1.06f, .at = {.06f, -.53f, -.58f}, .to = kFore, .space = body, .passes = true, .palm = kAhead}, {.time = 1.18f, .at = {.06f, -.50f, -.64f}, .to = kFore, .space = body, .palm = kAhead}, back(1.50f)};
constexpr XrVector3f kToss1{.5f, 0, -.87f};
constexpr Key kServe2[]{{.time = .16f, .at = {-.20f, -.70f, -.38f}, .to = kToss1, .space = body, .palm = kUp, .trigger = kClosed}, {.time = .30f, .at = {-.20f, -.72f, -.38f}, .to = kToss1, .space = body, .palm = kUp, .trigger = kClosed},
                        {.time = .40f, .at = {-.20f, -.61f, -.38f}, .to = kToss1, .space = body, .passes = true, .palm = kUp, .trigger = kClosed}, {.time = .50f, .at = {-.20f, -.39f, -.38f}, .to = kToss1, .space = body, .passes = true, .palm = kUp, .trigger = kOpen},
                        {.time = .53f, .at = {-.20f, -.33f, -.38f}, .to = kToss1, .space = body, .palm = kUp, .trigger = kOpen}, {.time = .75f, .at = {.15f, -.60f, -.20f}, .space = body, .trigger = kOpen}, back(1.0f, kBegan, kOpen)};
// Behind the ball and pushed towards the hole, which is where the player looks.
constexpr XrVector3f kShaft{0, -.97f, -.24f}, kFace{0, .24f, -.97f};
constexpr Key kPutt[]{{.time = .30f, .at = {.02f, -.72f, -.16f}, .to = kShaft, .space = body, .palm = kFace}, {.time = .62f, .at = {.02f, -.70f, .12f}, .to = kShaft, .space = body, .palm = kFace},
                      {.time = .77f, .at = {.02f, -.715f, .02f}, .to = kShaft, .space = body, .passes = true, .palm = kFace}, {.time = .97f, .at = {.02f, -.72f, -.30f}, .to = kShaft, .space = body, .passes = true, .palm = kFace},
                      {.time = 1.10f, .at = {.02f, -.70f, -.44f}, .to = kShaft, .space = body, .palm = kFace}, back(1.45f)};
// Turned as one about a line through the shoulders: it comes back to where it began.
constexpr Key kGolf[]{{.time = .20f, .at = {.05f, -.72f, -.40f}, .to = {0, -.94f, -.34f}, .space = body, .palm = {-1, 0, 0}}, {.time = .42f, .at = {.46f, -.48f, -.22f}, .to = {.83f, -.55f, -.06f}, .space = body, .passes = true, .palm = {-.5f, -.7f, -.51f}},
                      {.time = .62f, .at = {.41f, -.07f, .08f}, .to = {.83f, .22f, .51f}, .space = body, .palm = {.5f, -.7f, -.51f}}, {.time = .76f, .at = {.51f, -.27f, -.07f}, .to = {.96f, -.17f, .23f}, .space = body, .passes = true, .palm = {0, -.8f, -.59f}},
                      {.time = .84f, .at = {.46f, -.48f, -.22f}, .to = {.83f, -.55f, -.06f}, .space = body, .passes = true, .palm = {-.5f, -.7f, -.51f}}, {.time = .90f, .at = {.30f, -.65f, -.34f}, .to = {.48f, -.84f, -.26f}, .space = body, .passes = true, .palm = {-.87f, -.4f, -.3f}},
                      {.time = .945f, .at = {.05f, -.72f, -.40f}, .to = {0, -.94f, -.34f}, .space = body, .passes = true, .palm = {-1, 0, 0}}, {.time = .99f, .at = {-.21f, -.69f, -.37f}, .to = {-.48f, -.84f, -.26f}, .space = body, .passes = true, .palm = {-.87f, .4f, .3f}},
                      {.time = 1.06f, .at = {-.41f, -.55f, -.28f}, .to = {-.83f, -.55f, -.06f}, .space = body, .passes = true, .palm = {-.5f, .7f, .51f}}, {.time = 1.25f, .at = {-.46f, -.14f, .02f}, .to = {-.83f, .22f, .51f}, .space = body, .palm = {.5f, .7f, .51f}},
                      back(1.60f)};
constexpr Key kBat[]{{.time = .18f, .at = {.30f, -.22f, .12f}, .to = {.35f, .75f, .55f}, .space = body}, {.time = .28f, .at = {.36f, -.42f, -.22f}, .to = {.95f, .1f, .1f}, .space = body, .passes = true},
                     {.time = .34f, .at = {.16f, -.44f, -.50f}, .to = {.4f, -.05f, -.92f}, .space = body, .passes = true}, {.time = .40f, .at = {-.14f, -.40f, -.52f}, .to = {-.8f, 0, -.6f}, .space = body, .passes = true},
                     {.time = .50f, .at = {-.36f, -.16f, -.24f}, .to = {-.75f, .5f, .4f}, .space = body}, back(.80f)};
constexpr Key kBasket[]{{.time = .22f, .at = {.12f, -.22f, -.12f}, .to = {0, .87f, -.5f}, .space = body}, {.time = .32f, .at = {.12f, -.02f, -.25f}, .to = {0, .87f, -.5f}, .space = body, .passes = true},
                        {.time = .39f, .at = {.12f, .27f, -.46f}, .to = {0, .8f, -.6f}, .space = body, .passes = true, .grip = kOpen, .trigger = kOpen}, {.time = .42f, .at = {.12f, .37f, -.53f}, .to = {0, .5f, -.87f}, .space = body, .passes = true, .grip = kOpen, .trigger = kOpen},
                        {.time = .50f, .at = {.12f, .42f, -.58f}, .to = {0, -.3f, -.95f}, .space = body, .grip = kOpen, .trigger = kOpen}, back(.85f, kOpen, kOpen)};
constexpr Key kBasket2[]{{.time = .22f, .at = {.10f, -.22f, -.15f}, .to = {0, .87f, -.5f}, .space = body}, {.time = .32f, .at = {.10f, -.02f, -.28f}, .to = {0, .9f, -.4f}, .space = body}, {.time = .60f, .at = {.12f, -.02f, -.30f}, .to = {0, .9f, -.4f}, .space = body}, back(.85f)};
constexpr Key kCast[]{{.time = .25f, .at = {.26f, .02f, .02f}, .to = {0, .8f, .6f}, .space = body, .trigger = kClosed}, {.time = .31f, .at = {.26f, .03f, -.10f}, .to = {0, .98f, .17f}, .space = body, .passes = true, .trigger = kClosed},
                      {.time = .37f, .at = {.26f, -.02f, -.32f}, .to = {0, .87f, -.5f}, .space = body, .passes = true, .trigger = kOpen}, {.time = .43f, .at = {.26f, -.10f, -.50f}, .to = {0, .42f, -.91f}, .space = body, .trigger = kOpen},
                      {.time = .75f, .at = {.28f, -.18f, -.40f}, .to = {0, .94f, -.34f}, .space = body, .trigger = kOpen}, back(.95f, kBegan, kOpen)};
// Some games wind the line in by the rod hand's trigger, others by a crank beside the rod: round it goes, twice a second.
constexpr XrVector3f kRod{0, .94f, -.34f};
constexpr Key kReel[]{{.time = .12f, .at = {.28f, -.18f, -.40f}, .to = kRod, .space = body, .trigger = kClosed}, {.time = .70f, .at = {.28f, -.18f, -.40f}, .to = kRod, .space = body, .trigger = kClosed}, back(.95f, kBegan, kOpen)};
constexpr Key kReel2[]{{.time = .16f, .at = {-.38f, -.24f, -.44f}, .space = body}, {.time = .20f, .at = {-.38f, -.24f, -.44f}, .space = body, .passes = true, .grip = kClosed}, {.time = .325f, .at = {-.38f, -.30f, -.50f}, .space = body, .passes = true, .grip = kClosed},
                       {.time = .45f, .at = {-.38f, -.36f, -.44f}, .space = body, .passes = true, .grip = kClosed}, {.time = .575f, .at = {-.38f, -.30f, -.38f}, .space = body, .passes = true, .grip = kClosed},
                       {.time = .70f, .at = {-.38f, -.24f, -.44f}, .space = body, .passes = true, .grip = kClosed}, back(.95f)};
constexpr Key kRodUp[]{{.time = .08f, .at = {.28f, -.03f, -.30f}, .to = {0, .91f, .42f}, .space = body}, {.time = .36f, .at = {.28f, -.18f, -.40f}, .to = kRod, .space = body}, back(.55f)};

// --- Magic. ---
constexpr Key kFireball[]{{.time = .10f, .at = {.15f, -.22f, -.38f}, .palm = kDown, .trigger = kClosed}, {.time = .34f, .at = {.15f, -.22f, -.38f}, .palm = kUp, .trigger = kClosed}, {.time = .46f, .at = {.20f, -.10f, -.20f}, .to = {0, .5f, -.87f}, .palm = {-1, 0, 0}, .trigger = kClosed},
                          {.time = .58f, .at = {.10f, -.03f, -.48f}, .to = {0, .2f, -1}, .passes = true, .trigger = kOpen}, {.time = .64f, .at = {.05f, 0, -.64f}, .to = {0, 0, -1}, .trigger = kOpen}, back(.92f, kBegan, kOpen)};
constexpr XrVector3f kStop{0, .9f, -.4f}, kFlat{0, -.4f, -.9f};
constexpr Key kForcePush[]{{.time = .20f, .at = {.18f, -.32f, -.12f}, .to = kStop, .palm = kFlat, .grip = kClosed}, {.time = .34f, .at = {.10f, -.12f, -.60f}, .to = kStop, .passes = true, .palm = kFlat, .grip = kClosed},
                           {.time = .39f, .at = {.09f, -.10f, -.70f}, .to = kStop, .palm = kFlat, .grip = kOpen}, {.time = .50f, .at = {.09f, -.10f, -.70f}, .to = kStop, .palm = kFlat, .grip = kOpen}, back(.75f)};
constexpr Key kBlast[]{{.time = .16f, .at = {.07f, -.25f, -.28f}, .to = {0, .5f, -.87f}, .trigger = kClosed}, {.time = .28f, .at = {.08f, -.16f, -.52f}, .to = {0, .3f, -.95f}, .passes = true, .trigger = kOpen},
                       {.time = .33f, .at = {.08f, -.12f, -.64f}, .to = {0, .2f, -1}, .trigger = kOpen}, {.time = .45f, .at = {.08f, -.12f, -.64f}, .to = {0, .2f, -1}, .trigger = kOpen}, back(.70f, kBegan, kOpen)};
constexpr Key kCircles[]{{.time = .16f, .at = {.22f, .04f, -.42f}, .passes = true, .trigger = kClosed}, {.time = .335f, .at = {.36f, -.10f, -.42f}, .passes = true, .trigger = kClosed}, {.time = .51f, .at = {.22f, -.24f, -.42f}, .passes = true, .trigger = kClosed},
                         {.time = .685f, .at = {.08f, -.10f, -.42f}, .passes = true, .trigger = kClosed}, {.time = .86f, .at = {.22f, .04f, -.42f}, .passes = true, .trigger = kClosed}, back(1.05f, kBegan, kOpen)};
// Aims, closes and draws it in; what comes flying stays in the closed hand.
constexpr Key kToMe[]{{.time = .12f, .at = {.10f, -.10f, -.60f}, .grip = kOpen}, {.time = .22f, .at = {.10f, -.10f, -.60f}, .grip = kClosed}, {.time = .32f, .at = {.10f, -.10f, -.60f}, .grip = kClosed, .trigger = kClosed},
                      {.time = .44f, .at = {.18f, -.20f, -.26f}, .to = {0, .3f, -.95f}, .grip = kClosed, .trigger = kClosed}, back(.70f, kClosed, kOpen)};

// --- Arms that carry the player: what the hands press moves back, the player ahead (docs/controls.md). A push is a
// straight line at an even speed; Rig::follow makes those off the ground. No last key leads back to the hand's rest: that
// may be the ground, which wants to be touched slowly. ---
constexpr XrVector3f kFlatAhead{0, -.4f, -.92f}, kEdge{0, -.3f, -.95f};
constexpr Key kWall[]{{.time = .06f, .at = {.15f, -.10f, -.15f}, .to = {.5f, 0, -.87f}, .space = body}, {.time = .21f, .at = {1.0f, -.60f, .10f}, .to = {.9f, 0, -.44f}, .space = body, .passes = true, .even = true},
                      {.time = .30f, .at = {.30f, -.30f, -.20f}, .to = {.4f, 0, -.9f}, .space = body, .passes = true}, {.time = .42f, .at = {.20f, -.10f, -.30f}, .space = body}};
constexpr Key kBrake[]{{.time = .05f, .at = {.22f, -.45f, -.40f}, .to = kFlatAhead, .space = body}, {.time = .36f, .at = {.22f, -.83f, -.60f}, .to = kFlatAhead, .space = body, .even = true}};
constexpr Key kTag[]{{.time = .10f, .at = {.05f, -.08f, -1.15f}, .passes = true}, {.time = .16f, .at = {-.12f, -.08f, -1.10f}}, {.time = .30f, .at = {.20f, -.22f, -.42f}}};
// Up beside the head, over the edge, and down with it.
constexpr Key kHaul[]{{.time = .05f, .at = {.24f, -.05f, -.16f}, .to = {0, .6f, -.8f}, .space = body, .passes = true}, {.time = .18f, .at = {.22f, .72f, -.16f}, .to = {0, .6f, -.8f}, .space = body, .passes = true}, {.time = .25f, .at = {.18f, .74f, -.52f}, .to = kEdge, .space = body},
                      {.time = .30f, .at = {.18f, .42f, -.56f}, .to = kEdge, .space = body, .passes = true}, {.time = .58f, .at = {.22f, -.62f, -.08f}, .to = kFlatAhead, .space = body, .passes = true, .even = true},
                      {.time = .68f, .at = {.30f, -.30f, -.10f}, .to = kFlatAhead, .space = body, .passes = true}, {.time = .82f, .at = {.20f, .10f, -.35f}, .space = body}};
constexpr Key kHang[]{{.time = .05f, .at = {.24f, -.05f, -.16f}, .to = {0, .6f, -.8f}, .space = body, .passes = true}, {.time = .18f, .at = {.22f, .72f, -.16f}, .to = {0, .6f, -.8f}, .space = body, .passes = true}, {.time = .25f, .at = {.18f, .74f, -.52f}, .to = kEdge, .space = body},
                      {.time = .50f, .at = {.22f, .20f, -.54f}, .to = kEdge, .space = body}, {.time = .70f, .at = {.22f, .10f, -.54f}, .to = kEdge, .space = body}, {.time = .85f, .at = {.22f, -.68f, 0}, .to = kFlatAhead, .space = body, .passes = true, .even = true},
                      {.time = 1.0f, .at = {.30f, -.20f, 0}, .to = kFlatAhead, .space = body, .passes = true}, {.time = 1.3f, .at = {.22f, .15f, -.40f}, .space = body}};
constexpr Key kHangs[]{{.time = .25f, .at = {.25f, -.10f, -.20f}, .space = body}, {.time = 1.3f, .at = {.25f, -.10f, -.20f}, .space = body}};
// Both hands on a trunk's two sides, squeezed and drawn down; between two walls the other way round.
constexpr XrVector3f kBark{0, .2f, -.98f}, kSides{.5f, .2f, -.84f};
constexpr Key trunk(float time, float x, float y, float z, bool even = false) { return {.time = time, .at = {x, y, z}, .to = kBark, .space = body, .passes = true, .even = even, .grip = kOpen}; }
constexpr Key kPinch[]{trunk(.12f, .50f, .50f, -.45f), trunk(.22f, 0, .48f, -.45f, true), trunk(.57f, 0, -.60f, -.20f, true), trunk(.66f, .50f, -.45f, -.20f, true), trunk(.87f, .50f, .50f, -.45f), {.time = 1.0f, .at = {.30f, .10f, -.35f}, .space = body}};
constexpr Key sides(float time, float x, float y, float z, bool even = false) { return {.time = time, .at = {x, y, z}, .to = kSides, .space = body, .passes = true, .even = even, .grip = kOpen}; }
constexpr Key kCorner[]{sides(.12f, .30f, .50f, -.30f), sides(.24f, 1.0f, .48f, -.30f, true), sides(.59f, 1.0f, -.60f, -.15f, true), sides(.68f, .30f, -.45f, -.15f, true), sides(.89f, .30f, .50f, -.30f), {.time = 1.02f, .at = {.30f, .10f, -.35f}, .space = body}};
constexpr Key kSwim[]{{.time = .20f, .at = {.10f, -.36f, -.09f}, .passes = true, .grip = kOpen}, {.time = .59f, .at = {.08f, -.29f, -.60f}, .passes = true, .grip = kOpen}, {.time = .81f, .at = {.40f, -.32f, -.40f}, .to = {.6f, 0, -.8f}, .passes = true, .palm = {0, 0, 1}, .grip = kOpen},
                      {.time = 1.03f, .at = {.45f, -.39f, -.10f}, .to = {.6f, 0, -.8f}, .passes = true, .palm = {0, 0, 1}, .grip = kOpen}, {.time = 1.31f, .at = {.10f, -.36f, -.09f}, .passes = true, .grip = kOpen}, back(1.55f)};
constexpr XrVector3f kGrips{0, .1f, -1};
constexpr Key kClimb[]{{.time = .18f, .at = {.16f, .28f, -.62f}, .to = kGrips, .space = body, .grip = kOpen}, {.time = .28f, .at = {.16f, .28f, -.62f}, .to = kGrips, .space = body, .grip = kClosed}, {.time = .78f, .at = {.18f, -.44f, -.46f}, .to = kGrips, .space = body, .grip = kClosed},
                       {.time = .88f, .at = {.18f, -.44f, -.46f}, .to = kGrips, .space = body, .grip = kOpen}, {.time = 1.08f, .at = {.20f, -.02f, -.34f}, .to = kGrips, .space = body, .passes = true, .grip = kOpen}, {.time = 1.28f, .at = {.16f, .28f, -.62f}, .to = kGrips, .space = body, .grip = kOpen},
                       {.time = 1.38f, .at = {.16f, .28f, -.62f}, .to = kGrips, .space = body, .grip = kClosed}, back(1.65f)};
constexpr Key kClimb2[]{{.time = .18f, .at = {.18f, -.30f, -.44f}, .to = kGrips, .space = body, .grip = kOpen}, {.time = .28f, .at = {.18f, -.44f, -.46f}, .to = kGrips, .space = body, .grip = kOpen}, {.time = .48f, .at = {.20f, -.02f, -.34f}, .to = kGrips, .space = body, .passes = true, .grip = kOpen},
                        {.time = .68f, .at = {.16f, .28f, -.62f}, .to = kGrips, .space = body, .grip = kOpen}, {.time = .78f, .at = {.16f, .28f, -.62f}, .to = kGrips, .space = body, .grip = kClosed}, {.time = 1.38f, .at = {.18f, -.44f, -.46f}, .to = kGrips, .space = body, .grip = kClosed}, back(1.65f)};
constexpr Key kPullUp[]{{.time = .18f, .at = {.20f, .20f, -.58f}, .to = kGrips, .space = body, .grip = kOpen}, {.time = .28f, .at = {.20f, .20f, -.58f}, .to = kGrips, .space = body, .grip = kClosed}, {.time = .80f, .at = {.20f, -.70f, -.32f}, .to = {0, -.2f, -1}, .space = body, .grip = kClosed},
                        {.time = 1.05f, .at = {.20f, -.84f, .05f}, .to = {0, -.4f, -1}, .space = body, .grip = kClosed}, {.time = 1.13f, .at = {.20f, -.84f, .05f}, .to = {0, -.4f, -1}, .space = body, .grip = kOpen}, back(1.35f)};

// --- Things. ---
// At the lips, out and in again for games that count the bites.
constexpr XrVector3f kFeeds{-.2f, .9f, .4f};
constexpr Key kMouth[]{{.time = .30f, .at = {0, -.09f, -.08f}, .to = kFeeds}, {.time = 1.30f, .at = {0, -.09f, -.08f}, .to = kFeeds}, {.time = 1.50f, .at = {.04f, -.14f, -.28f}, .to = {-.1f, .5f, -.85f}}, {.time = 1.70f, .at = {0, -.09f, -.08f}, .to = kFeeds}, back(1.95f)};
constexpr Key kDrink[]{{.time = .30f, .at = {0, -.10f, -.16f}, .to = {0, .1f, -1}}, {.time = .65f, .at = {0, -.05f, -.14f}, .to = {0, .94f, .34f}}, {.time = .95f, .at = {.06f, -.14f, -.26f}, .to = {0, .1f, -1}}, back(1.15f)};
constexpr HeadKey kTips[]{{.time = .65f, .pitch = 12}, {.time = 1.0f}};
constexpr Key kHead[]{{.time = .26f, .at = {.03f, .13f, -.06f}, .to = {0, .5f, 1}}, {.time = .38f, .at = {.03f, .11f, -.03f}, .to = {0, .5f, 1}, .grip = kChange}, {.time = .48f, .at = {.03f, .13f, -.06f}, .to = {0, .5f, 1}, .grip = kChange}, back(.75f, kChange)};
constexpr Key kEar[]{{.time = .24f, .at = {.10f, -.03f, -.02f}, .to = {0, .95f, -.3f}}};
// The forearm before the chest, the back of the wrist up to the eyes.
constexpr Key kWatch[]{{.time = .26f, .at = {-.06f, -.11f, -.30f}, .to = {-1, 0, 0}, .palm = {0, -.35f, -.94f}}};
// Both ways a key can be turned: the wrist, and the hand round it.
constexpr Key kTurnKey[]{{.time = .16f, .at = {.04f, -.06f, -.52f}}, {.time = .28f, .at = {.04f, -.06f, -.52f}, .grip = kClosed}, {.time = .48f, .at = {.08f, -.10f, -.52f}, .passes = true, .palm = {-.4f, .92f, 0}, .grip = kClosed},
                         {.time = .68f, .at = {.077f, -.115f, -.52f}, .palm = {.35f, .94f, 0}, .grip = kClosed}, {.time = .76f, .at = {.077f, -.115f, -.52f}, .palm = {.35f, .94f, 0}}, back(.95f)};
constexpr Key kCrank[]{{.time = .18f, .at = {.05f, .02f, -.50f}}, {.time = .28f, .at = {.05f, .02f, -.50f}, .grip = kClosed}, {.time = .30f, .at = {.05f, .02f, -.50f}, .passes = true, .grip = kClosed}, {.time = .50f, .at = {.20f, -.13f, -.50f}, .passes = true, .grip = kClosed},
                       {.time = .70f, .at = {.05f, -.28f, -.50f}, .passes = true, .grip = kClosed}, {.time = .90f, .at = {-.10f, -.13f, -.50f}, .passes = true, .grip = kClosed}, {.time = 1.10f, .at = {.05f, .02f, -.50f}, .passes = true, .grip = kClosed}, back(1.35f)};
constexpr Key kLever[]{{.time = .18f, .at = {.05f, -.02f, -.56f}}, {.time = .30f, .at = {.05f, -.02f, -.56f}, .grip = kClosed}, {.time = .50f, .at = {.05f, -.24f, -.46f}, .passes = true, .grip = kClosed}, {.time = .70f, .at = {.05f, -.46f, -.54f}, .grip = kClosed},
                       {.time = .80f, .at = {.05f, -.46f, -.54f}}, back(1.0f)};
constexpr Key kPush[]{{.time = .12f, .at = {.10f, -.12f, -.26f}, .to = {0, .9f, -.4f}, .palm = kFlat}, {.time = .40f, .at = {.03f, -.06f, -.72f}, .to = {0, .9f, -.4f}, .palm = kFlat}, {.time = .52f, .at = {.03f, -.06f, -.72f}, .to = {0, .9f, -.4f}, .palm = kFlat}, back(.75f)};

// --- To others. ---
constexpr Key wave(float time, float x) { return {.time = time, .at = {x, .03f, -.42f}, .to = {(x - .28f) * 1.3f, 1, 0}, .palm = kAhead, .grip = kOpen}; }
constexpr Key kWave[]{wave(.25f, .28f), wave(.45f, .28f), wave(.57f, .46f), wave(.81f, .10f), wave(1.05f, .46f), wave(1.29f, .10f), wave(1.53f, .46f), wave(1.77f, .10f), wave(1.89f, .28f), back(2.10f)};
constexpr Key kThumb[]{{.time = .20f, .at = {.14f, -.12f, -.44f}, .to = {-.5f, .1f, -.86f}, .palm = {-.86f, 0, .5f}, .grip = kClosed, .trigger = kClosed}, {.time = .21f, .at = {.14f, -.12f, -.44f}, .to = {-.5f, .1f, -.86f}, .palm = {-.86f, 0, .5f}}};
constexpr Key kPoint[]{{.time = .16f, .at = {.10f, -.10f, -.56f}, .palm = kDown, .grip = kClosed, .trigger = kOpen}, {.time = .17f, .at = {.10f, -.10f, -.56f}, .palm = kDown}};
constexpr Key kClap[]{{.time = .12f, .at = {.24f, -.22f, -.38f}, .to = {-.15f, .45f, -.88f}, .palm = {-.75f, .66f, 0}, .grip = kOpen}, {.time = .25f, .at = {.03f, -.22f, -.40f}, .to = {-.1f, .45f, -.88f}, .palm = {-1, 0, 0}, .grip = kOpen},
                      {.time = .29f, .at = {.03f, -.22f, -.40f}, .to = {-.1f, .45f, -.88f}, .palm = {-1, 0, 0}, .grip = kOpen}, {.time = .49f, .at = {.24f, -.22f, -.38f}, .to = {-.15f, .45f, -.88f}, .palm = {-.75f, .66f, 0}, .grip = kOpen}, back(.65f)};
constexpr Key kHighFive[]{{.time = .24f, .at = {.22f, .02f, -.20f}, .to = kUp, .palm = kAhead, .grip = kOpen}, {.time = .42f, .at = {.10f, .02f, -.62f}, .to = kUp, .palm = kAhead, .grip = kOpen}, back(.70f)};
constexpr Key kFistBump[]{{.time = .22f, .at = {.16f, -.25f, -.25f}, .palm = kDown, .grip = kClosed, .trigger = kClosed}, {.time = .50f, .at = {.06f, -.08f, -.60f}, .palm = kDown, .grip = kClosed, .trigger = kClosed}, back(.75f)};
constexpr Key kShakeHands[]{{.time = .26f, .at = {.06f, -.28f, -.50f}, .grip = kOpen}, {.time = .36f, .at = {.06f, -.28f, -.50f}, .grip = kClosed}, {.time = .44f, .at = {.06f, -.24f, -.50f}, .passes = false, .grip = kClosed}, {.time = .60f, .at = {.06f, -.32f, -.50f}, .grip = kClosed},
                            {.time = .76f, .at = {.06f, -.24f, -.50f}, .grip = kClosed}, {.time = .84f, .at = {.06f, -.28f, -.50f}}, back(1.05f)};
constexpr Key kSalute[]{{.time = .22f, .at = {.11f, .05f, -.10f}, .to = {-.8f, .4f, -.15f}, .palm = {-.2f, -.8f, -.5f}, .grip = kOpen}, {.time = .50f, .at = {.26f, .02f, -.36f}, .to = {-.3f, .7f, -.7f}, .palm = {-.4f, -.7f, -.5f}, .grip = kOpen}, back(.70f)};
constexpr Key kShrug[]{{.time = .20f, .at = {.36f, -.18f, -.26f}, .to = {.6f, .2f, -1}, .palm = kUp, .grip = kOpen}};
constexpr HeadKey kShrugs[]{{.time = .20f, .up = -.03f}, {.time = .45f}};
constexpr Key kCheer[]{{.time = .18f, .at = {.24f, .26f, -.16f}, .to = kUp, .grip = kClosed}, {.time = .32f, .at = {.24f, .42f, -.12f}, .to = kUp, .grip = kClosed}, {.time = .46f, .at = {.24f, .26f, -.16f}, .to = kUp, .grip = kClosed}, back(.66f)};
constexpr Key kDance[]{{.time = .25f, .at = {.30f, .05f, -.34f}, .to = {.2f, 1, -.4f}}, {.time = .50f, .at = {.05f, -.40f, -.38f}, .to = {-.4f, .2f, -1}}, {.time = .75f, .at = {.40f, -.12f, -.26f}, .to = {.8f, .5f, -.5f}}, {.time = 1.0f, .at = {.05f, -.40f, -.38f}, .to = {-.4f, .2f, -1}},
                       {.time = 1.25f, .at = {.30f, .05f, -.34f}, .to = {.2f, 1, -.4f}}, back(1.45f)};
constexpr Key kDance2[]{{.time = .25f, .at = {.05f, -.40f, -.38f}, .to = {-.4f, .2f, -1}}, {.time = .50f, .at = {.30f, .05f, -.34f}, .to = {.2f, 1, -.4f}}, {.time = .75f, .at = {.05f, -.40f, -.38f}, .to = {-.4f, .2f, -1}}, {.time = 1.0f, .at = {.40f, -.12f, -.26f}, .to = {.8f, .5f, -.5f}},
                        {.time = 1.25f, .at = {.05f, -.40f, -.38f}, .to = {-.4f, .2f, -1}}, back(1.45f)};
constexpr HeadKey kGrooves[]{{.time = .25f, .side = .3f, .up = -.05f}, {.time = .50f, .side = -.3f, .up = -.05f}, {.time = .75f, .side = .3f, .up = -.10f}, {.time = 1.0f, .side = -.3f, .up = -.05f}, {.time = 1.25f, .side = .3f, .up = -.05f}, {.time = 1.5f}};
constexpr Key kTPose[]{{.time = .26f, .at = {.80f, -.20f, .03f}, .to = {1, 0, 0}, .space = body, .palm = kDown, .grip = kOpen}};

constexpr XrVector3f kCutsDown{0, -1, 0}, kCutsIn{-1, 0, 0};
// In the order of Move.
constexpr Movement kMovements[]{
    {.name = "throw"}, {.name = "slash", .waits = .13f, .strikes = true}, {.name = "punch", .lead = kPunch, .strikes = true}, {.name = "block"}, {.name = "bow"}, {.name = "wheel"}, {.name = "flight"},
    {.name = "crouch"}, {.name = "lie"}, {.name = "look_back"}, {.name = "about_face"},
    {.name = "lean", .head = kLean, .waits = .15f, .least = .3f},
    {.name = "duck", .head = kDuck, .waits = .16f, .least = .35f},
    {.name = "weave", .head = kWeave},
    {.name = "jump", .head = kJump},
    {.name = "nod", .head = kNod},
    {.name = "shake_head", .head = kShakeHead},
    {.name = "aim", .lead = kAim, .waits = .13f},
    {.name = "two_hands", .other = kTwoHands, .waits = .26f},
    {.name = "reload", .other = kReload},
    {.name = "reload_vest", .other = kReloadVest},
    {.name = "gun_belt", .lead = kGunToBelt},
    {.name = "rack", .other = kRack},
    {.name = "bolt", .other = kBolt},
    {.name = "pump", .other = kPump},
    {.name = "tip_down", .lead = kTipDown},
    {.name = "grenade", .lead = kGrenade, .other = kPin, .waits = 1.02f, .strikes = true},
    {.name = "shake_off", .lead = kShakeOff, .other = kShakeOff2, .waits = .34f, .repeats = .10f},
    {.name = "hip", .lead = kHip}, {.name = "other_hip", .lead = kOtherHip}, {.name = "belt", .lead = kBelt}, {.name = "chest", .lead = kChest},
    {.name = "shoulder", .lead = kShoulder}, {.name = "other_shoulder", .lead = kOtherShoulder}, {.name = "back", .lead = kBack},
    {.name = "floor", .lead = kFloor, .head = kStoops},
    {.name = "jab", .lead = kJab, .strikes = true}, {.name = "hook", .lead = kHook, .strikes = true}, {.name = "uppercut", .lead = kUppercut, .strikes = true},
    {.name = "body_blow", .lead = kBodyBlow, .head = kDips, .strikes = true},
    {.name = "flurry", .lead = kFlurry, .other = kFlurry2, .waits = .37f, .repeats = .07f},
    {.name = "stab", .lead = kStab, .strikes = true, .cuts = kCutsDown},
    {.name = "chop", .lead = kChop, .waits = .16f, .strikes = true, .cuts = kCutsDown},
    {.name = "spin", .lead = kSpin, .head = kWhirl, .cuts = kCutsIn},
    {.name = "fend", .lead = kFend, .waits = .11f, .cuts = kUp},
    {.name = "shield", .lead = kShield, .waits = .10f},
    {.name = "underarm", .lead = kUnderarm, .head = kBends, .waits = .36f, .charge = .8f},
    {.name = "toss", .lead = kToss, .waits = .26f, .charge = .7f},
    {.name = "dart", .lead = kDart, .waits = .13f, .charge = .5f, .strikes = true},
    {.name = "disc", .lead = kDisc, .waits = .25f, .charge = .7f},
    {.name = "forehand", .lead = kForehand, .waits = .14f, .charge = .5f},
    {.name = "backhand", .lead = kBackhand, .waits = .14f, .charge = .5f},
    {.name = "smash", .lead = kSmash, .waits = .16f, .charge = .5f},
    {.name = "serve", .lead = kServe, .other = kServe2},
    {.name = "putt", .lead = kPutt, .waits = .62f, .charge = 1.6f},
    {.name = "golf", .lead = kGolf, .waits = .62f, .charge = 1.4f},
    {.name = "bat", .lead = kBat, .waits = .18f, .charge = .5f},
    {.name = "basket", .lead = kBasket, .other = kBasket2, .waits = .22f, .charge = .7f},
    {.name = "cast", .lead = kCast, .waits = .25f, .charge = .7f},
    {.name = "reel", .lead = kReel, .other = kReel2, .waits = .70f, .repeats = .20f},
    {.name = "rod_up", .lead = kRodUp},
    {.name = "fireball", .lead = kFireball, .waits = .34f, .least = .3f, .strikes = true},
    {.name = "force_push", .lead = kForcePush, .strikes = true},
    {.name = "blast", .lead = kBlast, .other = kBlast, .waits = .16f, .least = .3f, .strikes = true},
    {.name = "circles", .lead = kCircles, .other = kCircles, .waits = .86f, .repeats = .16f},
    {.name = "to_me", .lead = kToMe, .waits = .44f, .least = .5f},
    {.name = "leap", .strikes = true},
    {.name = "launch", .waits = .16f, .strikes = true},
    {.name = "spring", .strikes = true},
    {.name = "wall", .lead = kWall, .strikes = true},
    {.name = "climb", .lead = kClimb, .other = kClimb2, .waits = 1.38f, .repeats = .28f},
    {.name = "pull_up", .lead = kPullUp, .other = kPullUp},
    {.name = "brake", .lead = kBrake, .other = kBrake, .waits = .36f, .least = .15f},
    {.name = "tag", .lead = kTag, .strikes = true},
    {.name = "haul", .lead = kHaul, .other = kHaul},
    {.name = "hang", .lead = kHang, .other = kHangs, .waits = .70f},
    {.name = "pinch", .lead = kPinch, .other = kPinch, .waits = .87f, .repeats = .12f},
    {.name = "corner", .lead = kCorner, .other = kCorner, .waits = .89f, .repeats = .12f},
    {.name = "swim", .lead = kSwim, .other = kSwim, .waits = 1.31f, .repeats = .20f},
    {.name = "mouth", .lead = kMouth, .waits = 1.70f, .repeats = .30f},
    {.name = "drink", .lead = kDrink, .head = kTips, .waits = .65f, .least = 1.6f},
    {.name = "head", .lead = kHead},
    {.name = "ear", .lead = kEar, .waits = .24f, .least = .4f},
    {.name = "watch", .lead = kWatch, .waits = .26f, .least = .4f},
    {.name = "turn_key", .lead = kTurnKey},
    {.name = "crank", .lead = kCrank, .waits = 1.10f, .repeats = .30f},
    {.name = "lever", .lead = kLever},
    {.name = "push", .lead = kPush, .strikes = true},
    {.name = "wave", .lead = kWave, .waits = 1.77f, .repeats = .81f},
    {.name = "thumb", .lead = kThumb, .waits = .20f, .least = .9f, .fingers = Fingers::thumb},
    {.name = "point", .lead = kPoint, .waits = .16f, .least = .6f, .fingers = Fingers::point},
    {.name = "clap", .lead = kClap, .other = kClap, .waits = .49f, .repeats = .12f},
    {.name = "high_five", .lead = kHighFive, .waits = .42f, .least = .2f},
    {.name = "fist_bump", .lead = kFistBump, .waits = .50f, .least = .5f},
    {.name = "shake_hands", .lead = kShakeHands, .waits = .76f, .repeats = .44f},
    {.name = "salute", .lead = kSalute, .waits = .22f, .least = .6f},
    {.name = "shrug", .lead = kShrug, .other = kShrug, .head = kShrugs, .waits = .20f, .least = .6f},
    {.name = "cheer", .lead = kCheer, .other = kCheer, .waits = .46f, .repeats = .18f},
    {.name = "dance", .lead = kDance, .other = kDance2, .head = kGrooves, .waits = 1.25f, .repeats = .25f},
    {.name = "t_pose", .lead = kTPose, .other = kTPose, .waits = .26f, .least = .6f},
};
static_assert(std::size(kMovements) == std::size_t(Move::count));

// Of a curve through two points with given speeds there: the parts that each point and each speed have.
struct Weights { float from, to, leaves, arrives; };
Weights weigh(float seconds, float now) {
  const float t = seconds > 0 ? std::clamp(now / seconds, 0.f, 1.f) : 1, t2 = t * t, t3 = t2 * t;
  return {2 * t3 - 3 * t2 + 1, 3 * t2 - 2 * t3, (t3 - 2 * t2 + t) * seconds, (t3 - t2) * seconds};
}
}  // namespace

const Movement& movement(Move move) { return kMovements[std::min(std::size_t(move), std::size(kMovements) - 1)]; }
Move move_named(std::string_view name) {
  for (std::size_t i = 0; i < std::size(kMovements); ++i)
    if (kMovements[i].name == name) return Move(i);
  return Move::count;
}

Spot between(Spot from, Spot to, Spot leaves, Spot arrives, float seconds, float now) {
  auto w = weigh(seconds, now);
  Spot out;
  out.at = from.at * w.from + to.at * w.to + leaves.at * w.leaves + arrives.at * w.arrives;
  // The same turn can be written two ways: the one nearer to where it comes from is the shorter way.
  if (from.turned.x * to.turned.x + from.turned.y * to.turned.y + from.turned.z * to.turned.z + from.turned.w * to.turned.w < 0) {
    w.to = -w.to;
    w.arrives = -w.arrives;
  }
  const auto mix = [&](float XrQuaternionf::* part) { return from.turned.*part * w.from + to.turned.*part * w.to + leaves.turned.*part * w.leaves + arrives.turned.*part * w.arrives; };
  out.turned = normalized(XrQuaternionf{mix(&XrQuaternionf::x), mix(&XrQuaternionf::y), mix(&XrQuaternionf::z), mix(&XrQuaternionf::w)});
  return out;
}
HeadKey head_at(std::span<const HeadKey> keys, float time) {
  const HeadKey start{};
  const int count = int(keys.size());
  const auto at = [&](int i) -> const HeadKey& { return i < 0 ? start : keys[std::size_t(std::min(i, count - 1))]; };
  int i = -1;
  while (i + 1 < count && at(i + 1).time <= time) ++i;
  if (i + 1 >= count) return at(count - 1);
  const auto &a = at(i), &b = at(i + 1);
  const auto w = weigh(b.time - a.time, time - a.time);
  const auto speed = [&](int of, float HeadKey::* what) {
    if (of < 0 || !at(of).passes) return 0.f;
    const auto &before = at(of - 1), &next = at(of + 1);
    return (next.*what - before.*what) / (next.time - before.time);
  };
  HeadKey out{time};
  for (const auto what : {&HeadKey::side, &HeadKey::up, &HeadKey::back, &HeadKey::yaw, &HeadKey::pitch, &HeadKey::roll})
    out.*what = a.*what * w.from + b.*what * w.to + speed(i, what) * w.leaves + speed(i + 1, what) * w.arrives;
  return out;
}
float ends(const Movement& move) {
  float out = 0;
  if (!move.lead.empty()) out = std::max(out, move.lead.back().time);
  if (!move.other.empty()) out = std::max(out, move.other.back().time);
  if (!move.head.empty()) out = std::max(out, move.head.back().time);
  return out;
}
}  // namespace flat::phone
