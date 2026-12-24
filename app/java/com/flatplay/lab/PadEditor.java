// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.annotation.SuppressLint;
import android.app.AlertDialog;
import android.content.Context;
import android.text.InputFilter;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Deque;
import java.util.List;
import java.util.function.Consumer;

/**
 * Changes a profile right where it is used: drag a control to its place, tap it to
 * say what it does. It lies over the touch controls, in a game and in the library,
 * where a figure does what the buttons say.
 */
@SuppressLint("ViewConstructor")
final class PadEditor extends FrameLayout implements PhoneControls.Editor {
    interface Host {
        /** The player is done: with the changed profile, or null if it stays as it was. */
        void done(Profile changed);
    }

    private static final int MOST_UNDO = 60;
    private final Context context;
    private final Ui ui;
    private final PhoneControls controls;
    private final Figure behind;  // null in a game
    private final boolean alone;  // there is no game: names can be typed
    private final Host host;
    private final Deque<String> before = new ArrayDeque<>();
    private final String first;
    private Profile profile;
    private View panel;           // what is open now
    private boolean moving;

    PadEditor(Context context, PhoneControls controls, Profile from, Figure behind, Host host) {
        super(context);
        this.context = context;
        this.controls = controls;
        this.behind = behind;
        alone = behind != null;
        this.host = host;
        ui = new Ui(context);
        profile = from.copy(from.id, from.name);  // the original stays as it is until the player is done
        load();
        first = profile.text();
        controls.edit(this);
        home();
    }
    private void load() {
        controls.load(profile);
        if (behind != null) arm(behind);
    }
    private void arm(Figure figure) {
        int finger = profile.way(Profile.FINGER);
        figure.blades = profile.way(Profile.STANCE) == 2 || finger >= Profile.MOVES_BLADE && finger <= Profile.SPINS;
        figure.bladeUp = profile.number(Profile.BLADE);
    }

    /** Whether anything is different from how it was. */
    boolean changed() { return !profile.text().equals(first); }
    Profile profile() { return profile; }
    /** Back closes what is open, then the editor. */
    void back() {
        Object open = panel == null ? null : panel.getTag();
        if ("recording".equals(open)) recorded(controls.body().stop());
        else if ("try".equals(open)) {
            controls.edit(this);
            home();
        } else if (open != null) home();
        else leave();
    }

    // --- What is open --------------------------------------------------------------------------
    private void open(View view, FrameLayout.LayoutParams place, Object tag) {
        closePicker();
        removeAllViews();
        panel = view;
        view.setTag(tag);
        addView(view, place);
    }

    /** The middle of the screen, where no control is, and slim, because there is little of it: what can be done with all of them. */
    private void home() {
        controls.pick(null);
        LinearLayout card = ui.column();
        card.setPadding(ui.px(6), ui.px(6), ui.px(6), ui.px(6));
        card.setBackground(ui.round(0xf01c232a, 18));
        TextView hint = ui.words("Drag to move, tap to change", 11, Ui.QUIET, false);
        hint.setGravity(Gravity.CENTER);
        card.addView(hint);
        View undo = ui.button("\u21B6", false, this::undo), cancel = ui.button("\u2715", false, this::leave);
        undo.setContentDescription("Undo");
        cancel.setContentDescription("Cancel");
        undo.setAlpha(before.isEmpty() ? 0.35f : 1);
        for (View row : new View[] {ui.button("\u2713 Done", true, this::finish), ui.button("\uFF0B Add", false, this::add), ui.button("\u25B6 Try", false, this::tryIt),
                ui.button("Hands", false, () -> choices(0)), ui.beside(undo, cancel)}) card.addView(row, new LinearLayout.LayoutParams(FILL, ui.px(41)) {{ topMargin = ui.px(5); }});
        ScrollView scroll = new ScrollView(context);  // for the lowest screens
        scroll.addView(card);
        FrameLayout.LayoutParams place = new FrameLayout.LayoutParams(ui.px(112), WRAP, Gravity.CENTER_HORIZONTAL | Gravity.BOTTOM);
        place.topMargin = ui.px(62);
        place.bottomMargin = Math.max(ui.px(4), (getHeight() - ui.px(62 + 270)) / 2);
        open(scroll, place, null);
    }
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT;

    /** It could not be kept: as if the player had not been done. */
    void goOn() {
        controls.edit(this);
        home();
    }
    private void finish() {
        controls.edit(null);
        closePicker();
        host.done(changed() ? profile : null);
    }
    private void leave() {
        if (!changed()) {
            finish();
            return;
        }
        LinearLayout card = ui.card();
        card.addView(ui.words("Keep your changes?", 17, Ui.TEXT, true));
        card.addView(ui.beside(ui.button("Keep", true, this::finish), ui.button("Forget them", false, () -> {
            controls.edit(null);
            host.done(null);
        })), ui.below(12));
        card.addView(ui.button("Go on changing", false, this::home), ui.below(8));
        open(card, new FrameLayout.LayoutParams(ui.px(320), WRAP, Gravity.CENTER), "leave");
    }

    // --- Changes, each of which can be taken back --------------------------------------------------
    private void change(Runnable edit) {
        before.push(profile.text());
        if (before.size() > MOST_UNDO) before.removeLast();
        edit.run();
        load();
    }
    private void undo() {
        if (before.isEmpty()) return;
        profile = Profile.read(profile.id, before.pop(), false);
        load();
        home();
    }

    @Override public void moving(PhoneControls.Item item) {
        if (moving || panel == null) return;
        moving = true;
        panel.animate().alpha(0.12f).setDuration(120);
    }
    @Override public void moved(PhoneControls.Item item) {
        moving = false;
        if (panel != null) panel.animate().alpha(1).setDuration(120);
        Profile.Place place = controls.place(item);
        change(() -> put(item.name(), item.own != null, place));
        if (panel != null && panel.getTag() == null) home();
    }
    private void put(String name, boolean own, Profile.Place place) {
        if (own) profile.moved.put(name, place);
        else if (profile.pad(name) != null) profile.pad(name).at = place;
    }
    @Override public void tapped(PhoneControls.Item item) {
        if (item == null) home();
        else if (item.own != null) own(item);
        else pad(item.pad.id);
    }

    // --- One control ---------------------------------------------------------------------------
    // It opens on the other side of the screen than what it is about.
    private void sheet(PhoneControls.Item about, LinearLayout list, Object tag) {
        ScrollView scroll = new ScrollView(context);
        list.setPadding(ui.px(14), ui.px(10), ui.px(14), ui.px(12));
        scroll.addView(list);
        scroll.setBackground(ui.round(0xf21c232a, 18));
        scroll.setClickable(true);
        boolean left = about != null && about.x > getWidth() / 2f;
        FrameLayout.LayoutParams place = new FrameLayout.LayoutParams(ui.px(330), WRAP, about == null ? Gravity.CENTER : Gravity.CENTER_VERTICAL | (left ? Gravity.START : Gravity.END));
        place.setMargins(ui.px(10), ui.px(10), ui.px(10), ui.px(10));
        open(scroll, place, tag);
    }
    private LinearLayout titled(String title, Runnable close) {
        LinearLayout list = ui.column(), head = ui.row();
        head.addView(ui.words(title, 17, Ui.TEXT, true), new LinearLayout.LayoutParams(0, WRAP, 1));
        head.addView(ui.button("\u2713", true, close), new LinearLayout.LayoutParams(ui.px(52), ui.px(40)));
        list.addView(head);
        return list;
    }
    private View stepper(String name, String value, Runnable less, Runnable more) {
        LinearLayout row = ui.row();
        row.addView(ui.words(name, 14, Ui.QUIET, false), new LinearLayout.LayoutParams(0, WRAP, 1));
        View minus = ui.button("\u2212", false, less), plus = ui.button("+", false, more);
        minus.setContentDescription(name + ": less");
        plus.setContentDescription(name + ": more");
        row.addView(minus, new LinearLayout.LayoutParams(ui.px(48), ui.px(42)));
        TextView now = ui.words(value, 15, Ui.TEXT, true);
        now.setGravity(Gravity.CENTER);
        row.addView(now, new LinearLayout.LayoutParams(ui.px(66), WRAP));
        row.addView(plus, new LinearLayout.LayoutParams(ui.px(48), ui.px(42)));
        row.setPadding(ui.px(14), 0, 0, 0);
        return row;
    }

    private static final String[][] NAMES = {{"leftStick", "Left stick"}, {"rightStick", "Right stick"}, {"leftTrigger", "Left trigger"}, {"leftGrip", "Left grip"}, {"rightTrigger", "Right trigger"},
            {"rightGrip", "Right grip"}, {"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"}, {"leftClick", "Left stick click"}, {"rightClick", "Right stick click"}, {"walk", "Walk"},
            {"mode", "Look or hands"}, {"options", "Settings"}, {"menu", "Menu button"}, {"moves", "Show or hide the buttons"}};
    private static String nameOf(String own) {
        for (String[] one : NAMES) if (one[0].equals(own)) return one[1];
        return own;
    }

    private void own(PhoneControls.Item item) {
        String name = item.own.name;
        LinearLayout list = titled(nameOf(name), this::home);
        float size = profile.sized.getOrDefault(name, 1f);
        list.addView(stepper("Size", Math.round(size * 100) + "%", () -> resize(item, size - 0.1f), () -> resize(item, size + 0.1f)), ui.below(8));
        list.addView(ui.button("Back to its usual place", false, () -> {
            change(() -> {
                profile.moved.remove(name);
                profile.sized.remove(name);
                if (usual().moved.containsKey(name)) profile.moved.put(name, usual().moved.get(name));
                if (usual().sized.containsKey(name)) profile.sized.put(name, usual().sized.get(name));
            });
            again(name);
        }), ui.below(8));
        if (!name.equals("options")) list.addView(ui.button("Hide it", false, () -> {
            change(() -> profile.hidden.add(name));
            home();
        }), ui.below(8));
        sheet(item, list, name);
    }
    /** The ready-made one it began as. */
    private Profile usual() {
        Profile usual = Profiles.builtIn(profile.like);
        return usual == null ? Profiles.builtIn(Profiles.STANDARD) : usual;
    }
    private void resize(PhoneControls.Item item, float size) {
        change(() -> profile.sized.put(item.own.name, Math.max(0.5f, Math.min(2.5f, size))));
        again(item.own.name);
    }
    // The same sheet, with what is new.
    private void again(String name) {
        controls.pick(name);
        PhoneControls.Item item = controls.picked();
        if (item == null) home();
        else tapped(item);
    }

    private void pad(String id) {
        Profile.Pad pad = profile.pad(id);
        PhoneControls.Item item = controls.picked();
        if (pad == null || item == null) {
            home();
            return;
        }
        LinearLayout list = titled((pad.icon() + "  " + pad.label()).trim(), this::home);
        Profile.Action does = pad.does(Profile.Gesture.TAP);
        list.addView(ui.line("Tap", describe(does), () -> pickFor(pad, Profile.Gesture.TAP, () -> pad(id))), ui.below(8));
        Profile.Step step = does == null || does.first() == null ? null : does.steps.get(0);
        if (does != null && does.single() && step != null && step.doing.handed()) list.addView(ui.line("Which hand", hand(step.hand), () -> {
            change(() -> nextHand(profile.pad(id).does(Profile.Gesture.TAP).steps.get(0)));
            again(id);
        }), ui.below(6));
        if (does != null && does.lasts()) list.addView(ui.line("Works", pad.stays ? "tap on, tap off" : "while you hold it", () -> {
            change(() -> profile.pad(id).stays = !pad.stays);
            again(id);
        }), ui.below(6));
        list.addView(stepper("Size", String.valueOf(Math.round(pad.size)), () -> size(id, pad.size - 2), () -> size(id, pad.size + 2)), ui.below(6));
        int swipes = pad.does.size() - (does == null ? 0 : 1);
        list.addView(ui.line("Swipes, long press", swipes == 0 ? "none" : swipes == 1 ? "one" : String.valueOf(swipes), () -> gestures(id)), ui.below(6));
        if (does != null) list.addView(ui.line("Several in a row", does.single() ? "no" : does.steps.size() + " steps", () -> steps(id)), ui.below(6));
        list.addView(ui.line("Also by", Profile.KEY_NAMES[key(pad.key)], () -> {
            change(() -> profile.pad(id).key = Profile.KEYS[(key(pad.key) + 1) % Profile.KEYS.length]);
            again(id);
        }), ui.below(6));
        list.addView(ui.line("With Moves off", pad.always ? "it stays" : "it goes, too", () -> {
            change(() -> profile.pad(id).always = !pad.always);
            again(id);
        }), ui.below(6));
        if (alone) list.addView(ui.line("Name and picture", pad.name.isEmpty() && pad.face.isEmpty() ? "the usual" : "your own", () -> rename(id)), ui.below(6));
        list.addView(ui.beside(ui.button("Copy", false, () -> copy(id)), ui.button("Remove", false, () -> {
            change(() -> profile.pads.remove(profile.pad(id)));
            home();
        })), ui.below(8));
        sheet(item, list, id);
    }
    private static int key(String key) {
        for (int i = 0; i < Profile.KEYS.length; i++) if (Profile.KEYS[i].equals(key)) return i;
        return 0;
    }
    private void size(String id, float size) {
        change(() -> profile.pad(id).size = Math.max(18, Math.min(80, size)));
        again(id);
    }
    private void copy(String id) {
        if (full()) return;
        change(() -> {
            Profile.Pad from = profile.pad(id), to = profile.add(Profile.Action.of(Doing.of("jab")));
            to.does.clear();
            from.does.forEach((gesture, action) -> to.does.put(gesture, Profile.Action.read(action.toString())));
            to.name = from.name;
            to.face = from.face;
            to.size = from.size;
            to.stays = from.stays;
            to.always = from.always;
        });
        again(profile.pads.get(profile.pads.size() - 1).id);
    }

    private static final String[] HAND_NAMES = {"the better one", "the other one", "left", "right", "in turn"};
    private static String hand(String hand) {
        for (int i = 0; i < HAND_NAMES.length; i++) if (Profile.Step.HANDS[i].equals(hand)) return HAND_NAMES[i];
        return HAND_NAMES[0];
    }
    private static void nextHand(Profile.Step step) {
        for (int i = 0; i < HAND_NAMES.length; i++) if (Profile.Step.HANDS[i].equals(step.hand)) {
            step.hand = Profile.Step.HANDS[(i + 1) % HAND_NAMES.length];
            return;
        }
    }
    private static String describe(Profile.Action action) {
        if (action == null) return "nothing";
        StringBuilder out = new StringBuilder();
        for (Profile.Step step : action.steps) {
            if (out.length() > 40) return out + "\u2026";
            out.append(out.length() == 0 ? "" : ", ").append(step.doing == null ? "recorded" : (step.doing.face + " " + step.doing.name).trim());
        }
        return out.toString();
    }

    // --- Swipes, a long press, and several things in a row ----------------------------------------------
    private static final String[] GESTURES = {"Tap", "Long press", "Swipe up", "Swipe down", "Swipe left", "Swipe right", "Swipe any way"};
    private void gestures(String id) {
        Profile.Pad pad = profile.pad(id);
        LinearLayout list = titled("Swipes, long press", () -> pad(id));
        list.addView(ui.words("One button can do six things. Make it larger, so that your thumb finds it.", 13, Ui.QUIET, false), ui.below(4));
        boolean everyWay = pad.does(Profile.Gesture.UP) != null && pad.does(Profile.Gesture.DOWN) != null && pad.does(Profile.Gesture.LEFT) != null && pad.does(Profile.Gesture.RIGHT) != null;
        for (Profile.Gesture gesture : Profile.Gesture.values()) if (gesture != Profile.Gesture.SWIPE || !everyWay || pad.does(gesture) != null)
            list.addView(ui.line(GESTURES[gesture.ordinal()], describe(pad.does(gesture)), () -> pickFor(pad, gesture, () -> gestures(id))), ui.below(6));
        sheet(controls.picked(), list, id);
    }
    private void pickFor(Profile.Pad pad, Profile.Gesture gesture, Runnable then) {
        boolean removable = pad.does(gesture) != null && pad.does.size() > 1;
        pick(false, removable, () -> record(action -> put(pad.id, gesture, action, false)), doing -> {
            change(() -> {
                if (doing == null) profile.pad(pad.id).does.remove(gesture);
                else put(pad.id, gesture, Profile.Action.of(doing), doing.stays);
            });
            controls.pick(pad.id);
            then.run();
        }, then);
    }
    private Profile.Pad put(String id, Profile.Gesture gesture, Profile.Action action, boolean stays) {
        Profile.Pad its = profile.pad(id), ready = usual().pad(id);
        its.does.put(gesture, action);
        if (gesture == Profile.Gesture.TAP) {
            its.stays = stays;
            // A name that was not the player's says what it did before.
            if (its.name.matches("Move \\d+") || ready != null && ready.name.equals(its.name) && ready.face.equals(its.face)) its.name = its.face = "";
        }
        if (its.does.size() > 1 && its.size < 34) its.size = 40;  // room for a swipe
        return its;
    }

    private void steps(String id) {
        Profile.Action action = profile.pad(id).does(Profile.Gesture.TAP);
        LinearLayout list = titled("Several in a row", () -> pad(id));
        for (int i = 0; i < action.steps.size(); i++) {
            int at = i;
            Profile.Step step = action.steps.get(i);
            LinearLayout row = ui.row();
            row.setPadding(ui.px(12), ui.px(4), 0, ui.px(4));
            row.setBackground(ui.round(Ui.RAISED, 12));
            row.addView(ui.words((i + 1) + ".  " + (step.doing == null ? "Recorded" : (step.doing.face + " " + step.doing.name).trim()), 14, Ui.TEXT, true), new LinearLayout.LayoutParams(0, WRAP, 1));
            boolean timed = step.doing != null && (step.doing.how != Doing.How.ONCE || step.doing.kind == Doing.Kind.WAIT);
            if (timed) {
                row.addView(ui.button("\u2212", false, () -> time(id, at, -1)), new LinearLayout.LayoutParams(ui.px(40), ui.px(40)));
                TextView time = ui.words(step.millis == 0 ? at == action.steps.size() - 1 ? "held" : "auto" : String.format(java.util.Locale.US, "%.2f s", step.millis / 1000f), 13, Ui.TEXT, false);
                time.setGravity(Gravity.CENTER);
                row.addView(time, new LinearLayout.LayoutParams(ui.px(52), WRAP));
                row.addView(ui.button("+", false, () -> time(id, at, 1)), new LinearLayout.LayoutParams(ui.px(40), ui.px(40)));
            }
            if (action.steps.size() > 1) {
                View drop = ui.button("\u2715", false, () -> {
                    change(() -> profile.pad(id).does(Profile.Gesture.TAP).steps.remove(at));
                    controls.pick(id);
                    steps(id);
                });
                drop.setContentDescription("Remove step " + (at + 1));
                row.addView(drop, new LinearLayout.LayoutParams(ui.px(44), ui.px(40)));
            }
            list.addView(row, ui.below(6));
        }
        if (action.steps.size() < Profile.MOST_STEPS) list.addView(ui.button("\uFF0B Then", true, () -> pick(true, false, null, doing -> {
            change(() -> {
                Profile.Step next = new Profile.Step(doing, doing.turns ? "turns" : Profile.Step.HANDS[0], doing.kind == Doing.Kind.WAIT ? 200 : 0);
                profile.pad(id).does(Profile.Gesture.TAP).steps.add(next);
            });
            controls.pick(id);
            steps(id);
        }, () -> steps(id))), ui.below(8));
        sheet(controls.picked(), list, id);
    }
    private void time(String id, int at, int way) {
        change(() -> {
            Profile.Step step = profile.pad(id).does(Profile.Gesture.TAP).steps.get(at);
            int by = step.millis >= 1000 ? 250 : step.millis >= 300 ? 100 : 50;
            step.millis = Math.max(step.doing.kind == Doing.Kind.WAIT ? 50 : 0, Math.min(Profile.LONGEST_STEP, step.millis + way * by));
        });
        controls.pick(id);
        steps(id);
    }

    // --- A new button --------------------------------------------------------------------------
    private boolean full() {
        if (profile.pads.size() < Profile.MOST_PADS) return false;
        tell("A profile has room for " + Profile.MOST_PADS + " buttons. Remove one first.");
        return true;
    }
    private void add() {
        if (full()) return;
        pick(false, false, () -> record(profile::add), doing -> {
            change(() -> profile.add(Profile.Action.of(doing)));
            again(profile.pads.get(profile.pads.size() - 1).id);
        }, this::home);
    }

    /** Everything a button can do, by kind; what is tapped is shown by the figure. */
    private void pick(boolean step, boolean removable, Runnable record, Consumer<Doing> chosen, Runnable back) {
        LinearLayout all = ui.row();
        all.setGravity(Gravity.TOP);
        all.setBackgroundColor(0xf412171b);
        all.setPadding(ui.px(14), ui.px(10), ui.px(14), ui.px(10));
        all.setClickable(true);

        LinearLayout list = ui.column();
        ScrollView scroll = new ScrollView(context);
        LinearLayout tiles = ui.column();
        scroll.addView(tiles);
        LinearLayout groups = ui.row();
        HorizontalScrollView slide = new HorizontalScrollView(context);
        slide.setHorizontalScrollBarEnabled(false);
        slide.addView(groups);
        LinearLayout top = ui.row();
        top.addView(ui.button("\u2039 Back", false, back));
        top.addView(slide, new LinearLayout.LayoutParams(0, WRAP, 1));
        list.addView(top);
        list.addView(scroll, new LinearLayout.LayoutParams(FILL, 0, 1));
        all.addView(list, new LinearLayout.LayoutParams(0, FILL, 1.9f));

        LinearLayout side = ui.column();
        side.setGravity(Gravity.CENTER_HORIZONTAL);
        FrameLayout stage = new FrameLayout(context);
        Figure figure = new Figure(context);
        arm(figure);
        stage.addView(figure, new FrameLayout.LayoutParams(FILL, FILL));
        side.addView(stage, new LinearLayout.LayoutParams(FILL, 0, 1));
        TextView name = ui.words("What should it do?", 17, Ui.TEXT, true), about = ui.words("Tap something to see it.", 13, Ui.QUIET, false);
        name.setGravity(Gravity.CENTER);
        about.setGravity(Gravity.CENTER);
        side.addView(name);
        side.addView(about, ui.below(4));
        LinearLayout use = ui.column();
        side.addView(use, ui.below(8));
        if (removable) use.addView(ui.button("Nothing", false, () -> chosen.accept(null)));
        if (record != null) use.addView(ui.button("\u25CF Record your own", false, record), ui.below(removable ? 6 : 0));
        LinearLayout.LayoutParams beside = new LinearLayout.LayoutParams(0, FILL, 1);
        beside.setMarginStart(ui.px(12));
        all.addView(side, beside);

        Body body = new Body();
        Acts acts = new Acts(body, new Still(), null);
        Consumer<Doing> show = doing -> {
            acts.stop(new ArrayList<>());
            body.letGo(Collections.emptySet());
            PhoneRuntime.letAll();
            name.setText((doing.face + "  " + doing.name).trim());
            about.setText(doing.about);
            use.removeAllViews();
            use.addView(ui.button("Use this", true, () -> chosen.accept(doing)));
            if (doing.kind == Doing.Kind.WAIT) return;
            Acts.Run run = acts.begin(Profile.Action.of(doing));
            figure.postDelayed(() -> run.end(0, 0), doing.how == Doing.How.AGAIN ? 2600 : 1100);
        };
        List<String> kinds = new ArrayList<>();
        for (String group : Doing.GROUPS) kinds.add(group);
        Consumer<String> fill = group -> {
            for (int i = 0; i < groups.getChildCount(); i++) groups.getChildAt(i).setAlpha(kinds.get(i).equals(group) ? 1 : 0.55f);
            tiles.removeAllViews();
            List<Doing> its = new ArrayList<>();
            for (Doing doing : Doing.all()) if (group.equals(doing.group)) its.add(doing);
            if (step) its.add(0, Doing.of("wait"));
            int columns = 4;
            for (int from = 0; from < its.size(); from += columns) {
                View[] row = new View[columns];
                for (int i = 0; i < columns; i++) row[i] = from + i < its.size() ? tile(its.get(from + i), show) : new View(context);
                tiles.addView(ui.beside(row), ui.below(8));
            }
            scroll.scrollTo(0, 0);
        };
        for (String group : kinds) {
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(WRAP, WRAP);
            place.setMarginStart(ui.px(8));
            groups.addView(ui.button(group, false, () -> fill.accept(group)), place);
        }
        fill.accept(lastGroup);
        for (int i = 0; i < kinds.size(); i++) {
            String group = kinds.get(i);
            groups.getChildAt(i).setOnClickListener(v -> {
                lastGroup = group;
                fill.accept(group);
            });
        }
        PhoneControls.Item picked = controls.picked();
        String was = picked == null ? null : picked.name();
        open(all, new FrameLayout.LayoutParams(FILL, FILL), "pick");
        shown = acts;
        PhoneRuntime.tries(true);  // until closePicker() the figure is the one that moves, also over a game
        PhoneRuntime.set(PhoneRuntime.FINGER_HOLDS, Profile.MOVES_HAND);
        PhoneRuntime.set(PhoneRuntime.STANCE, profile.way(Profile.STANCE));
        PhoneRuntime.set(PhoneRuntime.CROUCH_TO, profile.number(Profile.CROUCH));
        PhoneRuntime.set(PhoneRuntime.LEAN_BY, profile.number(Profile.LEAN));
        PhoneRuntime.set(PhoneRuntime.BLADE_UP, profile.number(Profile.BLADE));
        controls.pick(was);
    }
    private String lastGroup = Doing.BODY;
    private Acts shown;  // the figure's
    private void closePicker() {
        if (shown == null) return;
        shown.stop(new ArrayList<>());  // what it does over a game must not go on in that
        shown = null;
        PhoneRuntime.letAll();
        if (alone) PhoneRuntime.set(PhoneRuntime.FINGER_HOLDS, profile.way(Profile.FINGER));
        PhoneRuntime.tries(alone);
    }
    private View tile(Doing doing, Consumer<Doing> show) {
        LinearLayout tile = ui.column();
        tile.setGravity(Gravity.CENTER);
        tile.setPadding(ui.px(4), ui.px(8), ui.px(4), ui.px(8));
        tile.setMinimumHeight(ui.px(70));
        tile.setBackground(ui.round(Ui.RAISED, 14));
        TextView face = ui.words(doing.face.isEmpty() ? doing.name : doing.face, doing.face.isEmpty() ? 20 : 24, Ui.TEXT, true), name = ui.words(doing.name, 12, Ui.TEXT, false);
        face.setGravity(Gravity.CENTER);
        name.setGravity(Gravity.CENTER);
        name.setMaxLines(1);
        tile.addView(face);
        tile.addView(name);
        tile.setContentDescription(doing.name + ". " + doing.about);
        return ui.pressable(tile, 14, () -> show.accept(doing));
    }
    /** The figure's hands: empty, the right one the better. */
    private static final class Still implements Acts.Hands {
        @Override public boolean holds(int hand) { return false; }
        @Override public void close(int hand, boolean closed) { PhoneRuntime.button(PhoneRuntime.TOUCH, Acts.grip(hand), closed ? 1 : 0); }
        @Override public void wrist(int hand) {
            if (hand >= 0) PhoneRuntime.turn(hand, 0.3f, 0, 1.2f);
        }
        @Override public boolean leftHanded() { return false; }
        @Override public boolean oneRemote() { return false; }
        @Override public float turnStep() { return 45; }
    }

    // --- Trying and recording ---------------------------------------------------------------------
    private void tryIt() {
        controls.edit(null);
        pill(ui.button("\u270E Go on changing", true, () -> {
            controls.edit(this);
            home();
        }), "try");
    }
    // Small, and where no control is: these work now.
    private void pill(View view, Object tag) {
        FrameLayout.LayoutParams place = new FrameLayout.LayoutParams(WRAP, WRAP, Gravity.CENTER_HORIZONTAL | Gravity.TOP);
        place.topMargin = ui.px(66);
        open(view, place, tag);
    }
    /** Where a recording goes: gives its button. */
    private interface Into {
        Profile.Pad put(Profile.Action recorded);
    }
    private Into into;
    private boolean fullOfTapes() {
        profile.tapes.keySet().removeIf(name -> !(profile.text() + "\n").matches("(?s).*tape:" + name + "\\b.*"));  // of buttons that are gone
        if (profile.tapes.size() < Profile.MOST_TAPES) return false;
        tell("A profile has room for " + Profile.MOST_TAPES + " recordings. Remove a button with one first.");
        return true;
    }
    private void record(Into into) {
        if (fullOfTapes()) return;
        this.into = into;
        LinearLayout card = ui.card();
        card.addView(ui.words("Record your own move", 17, Ui.TEXT, true));
        card.addView(ui.words("Tap Start and do it with the controls: press grips and triggers, use your buttons, look around. To draw with the hands themselves, tap Look at the top first: "
                + "then each side of the screen holds one. Tap Stop, and the button does all of it again, just like that.", 14, Ui.QUIET, false), ui.below(6));
        card.addView(ui.beside(ui.button("\u25CF Start", true, this::recording), ui.button("Back", false, this::home)), ui.below(12));
        open(card, new FrameLayout.LayoutParams(ui.px(380), WRAP, Gravity.CENTER), "record");
    }
    private void recording() {
        controls.edit(null);
        controls.body().record();
        TextView stop = ui.button("\u25A0 Stop", true, () -> recorded(controls.body().stop()));
        pill(stop, "recording");
        Runnable[] tick = new Runnable[1];
        tick[0] = () -> {
            if (!controls.body().recording()) return;
            int now = controls.body().recorded();
            if (now > Tape.LONGEST) {
                recorded(controls.body().stop());
                return;
            }
            stop.setText(String.format(java.util.Locale.US, "\u25A0 Stop  %.1f s", now / 1000f));
            stop.postDelayed(tick[0], 100);
        };
        tick[0].run();
    }
    private void recorded(Tape tape) {
        controls.edit(this);
        String data = tape == null ? "" : tape.toString();
        if (data.isEmpty() || into == null) home();
        else if (tape.full() || data.length() >= Profile.LONGEST_TAPE) tell("That was more than one button can keep. Try it shorter, or with fewer fingers at once.");
        else {
            String[] id = new String[1];
            change(() -> {
                int n = 1;
                while (profile.tapes.containsKey("r" + n)) n++;
                Profile.Action action = new Profile.Action();
                action.steps.add(new Profile.Step("r" + n));
                Profile.Pad pad = into.put(action);
                profile.tapes.put("r" + n, data);
                if (pad.simple()) pad.name = "Move " + n;
                id[0] = pad.id;
            });
            again(id[0]);
        }
    }
    private void tell(String what) {
        LinearLayout card = ui.card();
        card.addView(ui.words(what, 15, Ui.TEXT, false));
        card.addView(ui.button("OK", true, this::home), ui.below(12));
        open(card, new FrameLayout.LayoutParams(ui.px(340), WRAP, Gravity.CENTER), "tell");
    }

    // --- How hands and sticks behave ---------------------------------------------------------------
    private static final String[][] CHOICES = {{Profile.START, "It begins with", "looking around", "a hand under each thumb"},
            {Profile.ONE, "Then you move", "each hand on its side", "one hand, everywhere"},
            {Profile.FINGER, "There a finger", "moves the hand", "moves the tip of a blade", "swings a blade, once a swipe", "swings a blade until it hits", "points a gun and fires"},
            {Profile.STANCE, "Hands rest", "relaxed", "up, on guard", "with blades up", "gun hand in the middle"},
            {Profile.GRIPS, "Grips", "a tap keeps them closed", "closed while you hold them"},
            {Profile.CLIMBS, "Grips also", "do nothing more", "reach out and pull you"},
            {Profile.STICK, "Left stick", "is the game's", "walks you round the room", "runs on your arms"},
            {Profile.SMALL, "Magazines, pins", "as games usually have it", "with the trigger", "with the grip"},
            {Profile.CROSSHAIR, "Mark in the middle", "no", "yes"},
            {Profile.TILT, "Tilting the phone", "does nothing", "leans your head"},
            {Profile.PADS, "Your buttons", "are always shown", "come with Moves"}};
    private void choices(int scrolled) {
        LinearLayout list = titled("Hands and sticks", this::home);
        ScrollView[] scroll = new ScrollView[1];
        Runnable stay = () -> choices(scroll[0] == null ? 0 : scroll[0].getScrollY());
        for (String[] one : CHOICES) list.addView(ui.line(one[1], one[2 + profile.way(one[0])], () -> {
            change(() -> profile.choose(one[0], (profile.way(one[0]) + 1) % (one.length - 2)));
            stay.run();
        }), ui.below(6));
        number(list, Profile.FOCUS, "Both hands aim at", 1, " m", new float[] {2, 4, 8, 15, 30}, stay);
        number(list, Profile.CROUCH, "Crouching: height", 100, "%", new float[] {0.35f, 0.45f, 0.55f, 0.6f, 0.65f, 0.7f, 0.8f}, stay);
        number(list, Profile.LEAN, "Leaning", 100, " cm", new float[] {0, 0.2f, 0.35f, 0.45f, 0.6f}, stay);
        number(list, Profile.SLOW, "Looking while you aim", 100, "%", new float[] {0.25f, 0.35f, 0.5f, 0.7f, 1}, stay);
        number(list, Profile.BLADE, "Blades point up by", 1, "\u00B0", new float[] {0, 15, 30, 40, 45, 60, 75}, stay);
        if (!profile.hidden.isEmpty()) {
            list.addView(ui.heading("Hidden: tap to bring back"));
            List<View> chips = new ArrayList<>();
            for (String own : profile.hidden) chips.add(ui.button(nameOf(own), false, () -> {
                change(() -> profile.hidden.remove(own));
                stay.run();
            }));
            for (int i = 0; i < chips.size(); i += 2) list.addView(i + 1 < chips.size() ? ui.beside(chips.get(i), chips.get(i + 1)) : chips.get(i), ui.below(6));
        }
        list.addView(ui.button("All controls back to their places", false, () -> {
            Profile usual = usual();
            change(() -> {
                profile.moved.clear();
                profile.sized.clear();
                profile.hidden.clear();
                profile.moved.putAll(usual.moved);
                profile.sized.putAll(usual.sized);
                profile.hidden.addAll(usual.hidden);
                for (Profile.Pad pad : profile.pads) pad.at = usual.pad(pad.id) == null ? null : usual.pad(pad.id).at;
            });
            home();
        }), ui.below(12));
        sheet(null, list, "choices");
        scroll[0] = (ScrollView) panel;
        panel.post(() -> scroll[0].scrollTo(0, scrolled));
    }
    private void number(LinearLayout list, String key, String name, float times, String unit, float[] steps, Runnable then) {
        float now = profile.number(key);
        int at = 0;
        for (int i = 0; i < steps.length; i++) if (Math.abs(steps[i] - now) < Math.abs(steps[at] - now)) at = i;
        int here = at;
        list.addView(stepper(name, Math.round(now * times) + unit, () -> step(key, steps[Math.max(0, here - 1)], then), () -> step(key, steps[Math.min(steps.length - 1, here + 1)], then)), ui.below(6));
    }
    private void step(String key, float value, Runnable then) {
        change(() -> profile.choose(key, value));
        then.run();
    }

    // --- Names, where there is a keyboard ----------------------------------------------------------------
    private void rename(String id) {
        Profile.Pad pad = profile.pad(id);
        LinearLayout form = ui.column();
        form.setPadding(ui.px(22), ui.px(8), ui.px(22), 0);
        EditText name = field(pad.name, pad.label(), 14), face = field(pad.face, pad.icon(), 8);
        form.addView(ui.words("Name", 13, Ui.QUIET, false));
        form.addView(name);
        form.addView(ui.words("Picture: any emoji, or a letter", 13, Ui.QUIET, false), ui.below(8));
        form.addView(face);
        new AlertDialog.Builder(context).setTitle("Your button").setView(form).setPositiveButton("OK", (dialog, which) -> {
            change(() -> {
                profile.pad(id).name = Profile.line(name.getText().toString());
                profile.pad(id).face = Profile.icon(face.getText().toString());
            });
            again(id);
        }).setNegativeButton("Cancel", null).show();
    }
    private EditText field(String text, String hint, int longest) {
        EditText field = new EditText(context);
        field.setText(text);
        field.setHint(hint);
        field.setSingleLine(true);
        field.setFilters(new InputFilter[] {new InputFilter.LengthFilter(longest)});
        field.setSelection(field.getText().length());
        return field;
    }
}
