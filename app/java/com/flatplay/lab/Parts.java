package com.flatplay.lab;

import java.util.List;

/**
 * Android only makes screens and services that are in the manifest of an
 * installed app. A game's are not, so this app's manifest keeps places for them:
 * one for the screen a game starts with, some for its other screens and some for
 * its services. This says which part of a game is in which place. Uses only java.*.
 */
final class Parts {
    static final int SCREENS = 16, SERVICES = 8, HELPERS = 4;  // as many as the manifest has
    static final String START = "com.flatplay.lab.GameActivity", SCREEN = "com.flatplay.lab.GameScreen", SERVICE = "com.flatplay.lab.GameService", HELPER = "com.flatplay.lab.GameHelper";

    private Parts() {}

    /** Null when this app has no place left for that screen. */
    static String placeOfScreen(Game game, String type) {
        return type.equals(game.screen) ? START : place(SCREEN, game.screens, type, SCREENS);
    }
    static String placeOfService(Game game, String type) { return game.helpers.contains(type) ? place(HELPER, game.helpers, type, HELPERS) : place(SERVICE, game.services, type, SERVICES); }

    /** The game's own class for a place; null for anything else of this app's. */
    static String screenAt(Game game, String place) { return place.equals(START) ? game.screen : at(SCREEN, game.screens, place); }
    static String serviceAt(Game game, String place) { return place.startsWith(HELPER) ? at(HELPER, game.helpers, place) : at(SERVICE, game.services, place); }

    private static String place(String kind, List<String> all, String type, int places) {
        int index = all.indexOf(type);
        return index < 0 || index >= places ? null : kind + index;
    }

    private static String at(String kind, List<String> all, String place) {
        if (!place.startsWith(kind)) return null;
        try {
            int index = Integer.parseInt(place.substring(kind.length()));
            return index < all.size() ? all.get(index) : null;
        } catch (NumberFormatException other) {
            return null;
        }
    }
}
