// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/**
 * Does what the player's buttons say: one thing, a combo of several or a
 * recording. On the main thread.
 */
final class Acts {
    /** The hands of the pretend player, as the controls know them (PhoneControls). */
    interface Hands {
        boolean holds(int hand);               // something: its grip is closed
        void close(int hand, boolean closed);  // as by a tap on its grip, for good
        void wrist(int hand);                  // this one turns with the phone now; -1: none
        boolean leftHanded();
        boolean oneRemote();                   // there is only the right one
        float turnStep();                      // degrees
    }

    private static final int RAPID_MILLIS = 55, SHORT_MILLIS = 90, HELD_MILLIS = 260;

    /** One press of a button. */
    final class Run {
        final Profile.Action action;
        private int at = -1, hand;
        private Profile.Step now;
        private Tape tape;
        private long since;
        private boolean started, down;
        boolean over;      // the finger is gone
        boolean done;
        private final Runnable next = this::next, rapid = this::rapid, play = this::play;

        private Run(Profile.Action action) { this.action = action; }

        /** What it does right now; null between two things, and for a recording. */
        Doing doing() { return started && now != null ? now.doing : null; }
        int hand() { return hand; }
        private boolean last() { return at == action.steps.size() - 1; }

        private void next() {
            stop(0, 0);
            if (++at >= action.steps.size()) {
                finish();
                return;
            }
            now = action.steps.get(at);
            if (now.tape != null) {
                String recorded = tapes == null ? null : tapes.get(now.tape);
                tape = Tape.read(recorded == null ? "" : recorded);
                since = SystemClock.uptimeMillis();
                play();
                return;
            }
            start();
            if (done) return;
            boolean lasts = now.doing.how != Doing.How.ONCE;
            if (lasts && last() && now.millis == 0) {  // until the finger goes
                if (over) after(at == 0 ? 0 : HELD_MILLIS);
                return;
            }
            int millis = now.millis > 0 ? now.millis : now.doing.kind == Doing.Kind.MOVE && !lasts ? Math.round(1000 * PhoneRuntime.lasts(PhoneRuntime.move(now.doing.move)))
                    : lasts ? now.doing.kind == Doing.Kind.PRESS ? SHORT_MILLIS : HELD_MILLIS : 0;
            after(last() && !lasts ? 0 : millis);
        }
        private void after(int millis) {
            if (millis <= 0) next();
            else handler.postDelayed(next, millis);
        }
        private void finish() {
            done = true;
            handler.removeCallbacks(next);
            runs.remove(this);
        }

        private void start() {
            Doing doing = now.doing;
            hand = handOf(doing, now.hand);
            started = true;
            switch (doing.kind) {
                case MOVE:
                    apply(body.begin(doing.move, hand));
                    break;
                case PRESS:
                    body.press(doing.button, true);
                    break;
                case RAPID:
                    rapid();
                    break;
                case REACH:
                    body.reach(hand, hand == 0 ? -0.04f : 0.04f, 0);  // where the player looks, a little to the hand's own side
                    body.press(grip(hand), true);
                    break;
                case POKE:
                    body.poke(0, 0);
                    break;
                case WRIST:
                    hands.wrist(hand);
                    break;
                case CENTER:
                    PhoneRuntime.recenter();
                    break;
                case TURN:
                    body.look((float) Math.toRadians(hand == 0 ? hands.turnStep() : -hands.turnStep()), 0);
                    break;
                case WAIT:
                    break;
            }
        }
        // Ends what lasts; what was done at once ends by itself.
        private void stop(float x, float y) {
            if (tape != null) {
                handler.removeCallbacks(play);
                for (int button = 0; button < taped.length; button++) for (; taped[button] > 0; taped[button]--) body.press(button, false);
                tape = null;
            }
            if (!started) return;
            started = false;
            Doing doing = now.doing;
            switch (doing.kind) {
                case MOVE:
                    if (doing.how != Doing.How.ONCE) apply(body.end(doing.move, x, y));
                    break;
                case PRESS:
                    body.press(doing.button, false);
                    break;
                case RAPID:
                    handler.removeCallbacks(rapid);
                    if (down) body.press(doing.button, false);
                    down = false;
                    break;
                case REACH:
                    body.let(hand);
                    body.press(grip(hand), false);
                    break;
                case WRIST:
                    body.straighten(hand);
                    hands.wrist(-1);
                    break;
                default:
                    break;
            }
        }
        private void rapid() {
            down = !down;
            body.press(now.doing.button, down);
            handler.postDelayed(rapid, RAPID_MILLIS);
        }

        // Its presses are counted, so that none is left when it is cut short.
        private final int[] taped = new int[PhoneRuntime.BUTTONS];
        private void play() {
            if (tape == null) return;
            boolean more = tape.play((int) (SystemClock.uptimeMillis() - since), (what, with, move) -> {
                int button = what == 'b' ? Math.round(with[0]) : -1;
                if (button >= 0 && button < taped.length) {
                    if (with[1] > 0.5f) taped[button]++;
                    else if (taped[button] == 0) return;
                    else taped[button]--;
                }
                body.play(what, with, move);
            });
            if (more) {
                handler.postDelayed(play, 8);
                return;
            }
            // A hand that was closed at the end of it stays closed, as it did then.
            for (int hand = 0; hand < 2; hand++) if (taped[grip(hand)] > 0) hands.close(hand, true);
            next();
        }

        /** The finger goes, after a swipe that way. A combo is done to its end. */
        void end(float x, float y) {
            if (over || done) return;
            over = true;
            if (last() && started && now.millis == 0 && now.doing.how != Doing.How.ONCE) {
                stop(x, y);
                finish();
            }
        }
        /** Here and now, as if it had not been: nothing is thrown. */
        void cancel() {
            if (done) return;
            if (started && now.doing.kind == Doing.Kind.MOVE && now.doing.how != Doing.How.ONCE) {
                body.cancel(now.doing.move);
                started = false;
            }
            stop(0, 0);
            finish();
        }
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Body body;
    private final Hands hands;
    private final Map<String, String> tapes;
    private final List<Run> runs = new ArrayList<>();
    private int turn = -1;  // the hand that struck last

    Acts(Body body, Hands hands, Map<String, String> tapes) {
        this.body = body;
        this.hands = hands;
        this.tapes = tapes;
    }

    Run begin(Profile.Action action) {
        Run run = new Run(action);
        runs.add(run);
        run.next();
        return run;
    }
    /** What a quick tap does. */
    void tap(Profile.Action action) { begin(action).end(0, 0); }
    /** A swipe that way, y up, on a button that was not held. */
    Run swipe(Profile.Action action, float x, float y) {
        Run run = begin(action);
        if (run.doing() != null && run.doing().id.equals("slash")) run.end(x, y);
        return run;
    }

    /** Whether one of the buttons does this right now. */
    boolean does(String id) { return hand(id) >= 0; }
    /** And which hand; -1 for none. */
    int hand(String id) {
        for (Run run : runs) if (run.doing() != null && run.doing().id.equals(id)) return run.hand();
        return -1;
    }

    /** All of it ends, but for these. */
    void stop(List<Run> but) {
        for (Run run : new ArrayList<>(runs)) if (!but.contains(run)) run.cancel();
        turn = -1;
    }

    // --- Which hand ------------------------------------------------------------------------
    static int grip(int hand) { return hand == 0 ? PhoneRuntime.LEFT_GRIP : PhoneRuntime.RIGHT_GRIP; }
    int better() { return hands.oneRemote() || !hands.leftHanded() ? 1 : 0; }
    /** The one that holds something, or the player's better one. */
    private int main() { return hands.oneRemote() ? 1 : hands.holds(0) != hands.holds(1) ? hands.holds(0) ? 0 : 1 : better(); }

    private int handOf(Doing doing, String wanted) {
        if (doing.side >= 0) return doing.side;
        if (hands.oneRemote()) return 1;
        int main = doing.own ? better() : main();
        switch (wanted) {
            case "left": return 0;
            case "right": return 1;
            case "other": return 1 - main;
            case "turns":
                // Punches come from both hands in turn. With something in one of them, that one stabs.
                if (hands.holds(0) == hands.holds(1)) main = turn < 0 ? main : 1 - turn;
                return turn = main;
            default: break;
        }
        // What one hand holds then is the bow: the other draws.
        if (doing.id.equals("bow") && hands.holds(0) != hands.holds(1)) return 1 - main;
        // Some games hold with the trigger.
        boolean left = body.presses(PhoneRuntime.LEFT_TRIGGER), right = body.presses(PhoneRuntime.RIGHT_TRIGGER);
        if (doing.id.equals("throw") && !hands.holds(0) && !hands.holds(1) && left != right) return left ? 0 : 1;
        return main;
    }

    // What a hand held by a tap on its grip is let go in the move (rig.cpp), not by the next tap.
    private void apply(int change) {
        for (int hand = 0; hand < 2; hand++) {
            if ((change & 1 << hand) != 0) hands.close(hand, false);
            if ((change & 4 << hand) != 0) hands.close(hand, true);
        }
    }
}
