package com.flatplay.lab;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.Predicate;

/**
 * The processes that a game's maker gave its screens. A set-up, a menu or a launcher often has one of its own, and stays when the game
 * beside it ends its. Here all are in one. So when the game wants to end "its process", this says which of its own it means, and how
 * the rest goes on as it does on a headset. S is a screen, times are in milliseconds.
 */
final class Processes<S> {
    enum Then {
        /** Nothing of the game is left. */
        ENDS,
        /** The game goes on right here, without the screens in `along`. */
        STAYS,
        /** This process ends, and `next` opens in a new one. */
        ANEW
    }
    static final class End<S> {
        final Then then;
        final S next;
        final List<S> along;
        End(Then then, S next, List<S> along) {
            this.then = then;
            this.next = next;
            this.along = along;
        }
    }

    private final Map<S, String> there = new IdentityHashMap<>();  // the screens, each with the process it would have
    private final Map<String, Long> begun = new HashMap<>();       // those processes, and since when no screen of theirs is there: 0 while one is
    private final Set<String> over = new HashSet<>();              // those that the game ended
    private String playedIn;                                       // the one with the engine
    private static final long JUST_NOW = 5000;
    private long passedOver = -JUST_NOW;                           // when it was last not let end one

    synchronized void comes(S screen, String process) {
        there.put(screen, process);
        begun.put(process, 0L);
    }
    synchronized void goes(S screen, long now) {
        String process = there.remove(screen);
        if (process != null && !there.containsValue(process)) begun.computeIfPresent(process, (one, since) -> now);
    }
    /** The game plays in VR, on this screen. */
    synchronized void plays(S screen) { playedIn = there.get(screen); }

    /**
     * The game ends its process now.
     *
     * @param back   whether its code goes on when nothing happens, as after a signal. After System.exit it does not
     * @param asks   the process of the screen whose code this is; null when none has a part in it
     * @param coming the process of a screen that the game has called for and that is not there yet, or null
     */
    synchronized End<S> ends(boolean back, String asks, Predicate<S> closes, S front, String coming, long now) {
        if (!begun.containsKey(asks) && !over.contains(asks)) asks = null;
        Set<String> stay = new HashSet<>(), gone = new HashSet<>();
        List<S> along = new ArrayList<>();
        S next = null;
        for (Map.Entry<S, String> one : there.entrySet()) {
            S screen = one.getKey();
            if (closes.test(screen)) continue;
            if (one.getValue().equals(asks)) {
                along.add(screen);  // it would go with its process
                continue;
            }
            stay.add(one.getValue());
            if (next == null || screen == front) next = screen;
        }
        // Without an answer it is one whose last screen went just now. One that went long ago is not meant: then the player quits the game.
        if (asks != null) gone.add(asks);
        else for (Map.Entry<String, Long> one : begun.entrySet())
            if (!stay.contains(one.getKey()) && !one.getKey().equals(coming) && (one.getValue() == 0 || now - one.getValue() < JUST_NOW)) gone.add(one.getKey());
        // Many end a process in both ways, one right after the other. The first was passed over, and the second does not come back.
        boolean second = !back && now - passedOver < JUST_NOW;
        // A screen that was only called for is no reason to go on: Android makes it in the next process, where all is new.
        if (stay.isEmpty() || gone.isEmpty() && !second) return new End<>(Then.ENDS, null, new ArrayList<>());
        over.addAll(gone);
        begun.keySet().removeAll(gone);
        // An engine that expects to end goes on drawing and sounding otherwise.
        if (!back || gone.contains(playedIn)) return new End<>(Then.ANEW, next, new ArrayList<>());
        passedOver = now;
        return new End<>(Then.STAYS, next, along);
    }

    /** Whether a screen of this process needs a new one here, because the game ended it. So does one that had not begun when any was ended:
     *  what that left is still about, and some native code runs only once. */
    synchronized boolean isOver(String process) { return over.contains(process) || !over.isEmpty() && !begun.containsKey(process); }
}
