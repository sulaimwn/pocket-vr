// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace flat::phone {
class GameLibrary;

// For the tests alone, with setprop debug.flatplay.vk 1. GitHub's machines have no graphics processor: their Vulkan is
// drawn by the processor and says so, and engines do not start with that. There it calls itself a graphics processor, and
// the log shows what the game asks Vulkan for and what it gets.
void adapt_vulkan(const GameLibrary&);
// What a name of Vulkan's leads to then; null when it is to be looked up as ever.
void* chosen_vulkan(const char* name);
}  // namespace flat::phone
