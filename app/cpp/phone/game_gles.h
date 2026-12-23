// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace flat::phone {
// What games take for granted about a Quest's graphics driver and give up
// without, although they could do without it. Looks at the game's libraries,
// so call it once they are loaded and before they start drawing.
//
// - Meta's native samples, and the many games started from them, walk
//   eglGetConfigs for 8-bit colours with exactly no depth, stencil or samples.
//   Where every such configuration has a depth buffer, the plainest one is
//   said to have none.
// - They draw through GL_EXT_multisampled_render_to_texture without asking for
//   it. Where it is missing they draw without multisampling.
// - Unity's games draw both eyes at once, multisampled. Drivers that run on
//   Vulkan (Google's, on phones with Samsung's own chips among others) cannot
//   do both, and the games stay black: there they draw without multisampling.
//   Nor are they offered to measure time there, during which those drivers
//   refuse to draw both eyes at once.
// `folder` holds the game's libraries.
void adapt_game_gles(const char* folder);
}  // namespace flat::phone
