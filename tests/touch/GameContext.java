// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.content.Context;
import android.content.pm.PackageInfo;

/** For TouchTest: the game that PhoneSettings asks for. */
final class GameContext extends Context {
    static Game game;
    static PackageInfo about;
    static boolean remote;
    private static final GameContext CURRENT = new GameContext();

    static GameContext current() { return CURRENT; }
    static Game game() { return game; }
    static PackageInfo about() { return about; }
    static boolean asksForRoom() { return false; }
    static boolean asksForMarks() { return false; }
    static boolean takesRemote() { return remote; }
    static int headset() { return 2; }
}
