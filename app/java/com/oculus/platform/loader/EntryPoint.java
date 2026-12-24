package com.oculus.platform.loader;

import android.content.Context;

import com.flatplay.lab.Shell;

/**
 * Where a game's copy of Meta's Platform SDK looks for the rest of itself, and ends the
 * game when it finds none. It finds that nobody is signed in to Meta (app/cpp/phone/platform.h).
 */
public final class EntryPoint {
    private EntryPoint() {}

    /** Returns the address of a function that finds the SDK's others by their names. */
    public static long load64(Context game, Context from, int a, int b, int version, int c, int d) { return Shell.platform(); }

    /** The same for a 32-bit game. */
    public static long load32(Context game, Context from, int a, int b, int version, int c, int d) { return Shell.platform32; }
}
