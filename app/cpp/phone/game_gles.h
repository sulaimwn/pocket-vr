// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace flat::phone {
class GameLibrary;

// What games take for granted about a Quest's graphics driver and give up
// without, although they could do without it (adapt_game, imports.h).
//
// - Meta's native samples, and the many games started from them, walk
//   eglGetConfigs for 8-bit colours with exactly no depth, stencil or samples.
//   Where every such configuration has a depth buffer, the plainest one is
//   said to have none.
// - They draw through GL_EXT_multisampled_render_to_texture without asking for
//   it. Where it is missing they draw without multisampling.
// - Unity's, Unreal's and others draw both eyes at once, multisampled. Drivers that run on
//   Vulkan (Google's, on phones with Samsung's own chips among others) cannot
//   do both, and the games stay black: there they draw without multisampling.
//   Nor are they offered to measure time there, during which those drivers
//   refuse to draw both eyes at once. Those drivers also read shaders by the
//   letter, where Unreal's count on Qualcomm's compiler.
void adapt_graphics(const GameLibrary&);
// setprop debug.flatplay.gl 1: logs once each thing the driver has against the calls in this thread's context.
void hear_game_gles();
}  // namespace flat::phone
