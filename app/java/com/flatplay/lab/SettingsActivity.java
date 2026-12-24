// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.graphics.Canvas;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

/** The app's settings: the control profiles, the player's own and the built-in ones, and which game is played with which. */
public final class SettingsActivity extends Activity {
    private Ui ui;
    private LinearLayout content;
    private ScrollView all;
    private String open;  // the profile whose page this is, or null for the list
    private int scrolled;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        ui = new Ui(this);
        if (state != null) open = state.getString("open");
        content = ui.column();
        all = new ScrollView(this);
        all.addView(content);
        all.setFillViewport(true);
        all.setBackgroundColor(Ui.BACK);
        int edge = ui.px(20);
        all.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                view.setPadding(bars.left + edge, bars.top + edge, bars.right + edge, bars.bottom + edge);
            } else view.setPadding(edge, edge, edge, edge);
            return insets;
        });
        all.setPadding(edge, edge, edge, edge);
        setContentView(all);
    }
    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putString("open", open);
    }
    @Override
    protected void onResume() {
        super.onResume();
        show();
    }
    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (open == null) super.onBackPressed();
        else to(null);
    }

    private void to(String profile) {
        if (open == null) scrolled = all.getScrollY();
        open = profile;
        show();
        int where = profile == null ? scrolled : 0;
        all.post(() -> all.scrollTo(0, where));
    }
    private void show() {
        content.removeAllViews();
        Profile one = open == null ? null : Profiles.get(getDataDir(), open);
        if (one == null) list();
        else page(one);
    }
    private void header(String title, Runnable back) {
        LinearLayout row = ui.row();
        TextView arrow = ui.button("\u2039", false, back);
        arrow.setTextSize(22);
        arrow.setContentDescription("Back");
        row.addView(arrow, new LinearLayout.LayoutParams(ui.px(48), ui.px(48)));
        TextView words = ui.words(title, 24, Ui.TEXT, true);
        words.setAccessibilityHeading(true);
        words.setPadding(ui.px(14), 0, 0, 0);
        row.addView(words, new LinearLayout.LayoutParams(0, Ui.WRAP, 1));
        content.addView(row, ui.below(0));
    }

    // --- The list ----------------------------------------------------------------------------
    private void list() {
        header("Settings", this::finish);
        content.addView(ui.heading("Control profiles"), ui.below(8));
        content.addView(ui.words("A profile is how a kind of game is played on the screen: its buttons, what they do, and how your hands behave. "
                + "Every game gets one by itself. Choose another for it below, or make your own.", 14, Ui.QUIET, false), ui.below(2));
        content.addView(ui.beside(ui.button("\uFF0B Make your own", true, this::make), ui.button("Paste one", false, this::paste)), ui.below(12));
        List<Profile> own = Profiles.own(getDataDir());
        for (Profile one : own) content.addView(card(one), ui.below(12));

        List<Game> games = Game.every(getDataDir());
        if (!games.isEmpty()) {
            content.addView(ui.heading("Your games"), ui.below(14));
            games.sort((a, b) -> a.label.compareToIgnoreCase(b.label));
            for (Game game : games) {
                Profile its = Profiles.of(getDataDir(), game.name, game.label);
                boolean chosen = Profiles.choice(getDataDir(), game.name) != null;
                content.addView(ui.line(game.label, its.face + " " + its.name + (chosen ? "" : "  \u00B7 by itself"), () -> choose(this, game, this::show)), ui.below(8));
            }
        }
        content.addView(ui.heading("Ready-made"), ui.below(14));
        for (Profile one : Profiles.builtIn()) content.addView(card(one), ui.below(12));
    }

    private View card(Profile one) {
        LinearLayout card = ui.card(), head = ui.row(), words = ui.column();
        TextView face = ui.words(one.face, 28, Ui.TEXT, false);
        face.setGravity(Gravity.CENTER);
        head.addView(face, new LinearLayout.LayoutParams(ui.px(48), Ui.WRAP));
        words.addView(ui.words(one.name, 17, Ui.TEXT, true));
        if (!one.about.isEmpty()) words.addView(ui.words(one.about, 13, Ui.QUIET, false));
        words.setPadding(ui.px(10), 0, 0, 0);
        head.addView(words, new LinearLayout.LayoutParams(0, Ui.WRAP, 1));
        card.addView(head);
        StringBuilder faces = new StringBuilder();
        for (Profile.Pad pad : one.pads) if (!faces.toString().contains(pad.icon())) faces.append(pad.icon()).append("  ");
        if (faces.length() > 0) {
            TextView row = ui.words(faces.toString().trim(), 17, Ui.TEXT, false);
            row.setMaxLines(1);
            card.addView(row, ui.below(10));
        }
        return ui.pressable(card, 18, () -> to(one.id));
    }

    // --- One profile ----------------------------------------------------------------------------
    private void page(Profile one) {
        header(one.face + "  " + one.name, () -> to(null));
        if (!one.about.isEmpty()) content.addView(ui.words(one.about, 14, Ui.QUIET, false), ui.below(8));
        content.addView(new Preview(one), ui.below(14));
        if (one.builtIn) {
            content.addView(ui.button("Copy and change it", true, () -> name("Name your copy", "My " + one.name, name -> create(one, name))), ui.below(14));
            content.addView(ui.button("Use it for a game", false, () -> use(one)), ui.below(8));
        } else {
            content.addView(ui.button("Change it", true, () -> edit(one.id)), ui.below(14));
            content.addView(ui.beside(ui.button("Use it for a game", false, () -> use(one)), ui.button("Send it", false, () -> send(one))), ui.below(8));
            content.addView(ui.beside(ui.button("Name", false, () -> rename(one)), ui.button("Copy", false, () -> name("Name your copy", one.name, name -> create(one, name))),
                    ui.button("Delete", false, () -> delete(one))), ui.below(8));
        }
        StringBuilder with = new StringBuilder();
        for (Game game : Game.every(getDataDir())) if (Profiles.of(getDataDir(), game.name, game.label).id.equals(one.id)) with.append(with.length() == 0 ? "" : ", ").append(game.label);
        if (with.length() > 0) content.addView(ui.words("Played with it: " + with, 14, Ui.TEXT, false), ui.below(14));
        content.addView(ui.heading("Its buttons"), ui.below(10));
        for (Profile.Pad pad : one.pads) {
            String about = pad.does(Profile.Gesture.TAP) != null && pad.does.size() == 1 && pad.does(Profile.Gesture.TAP).first() != null ? pad.does(Profile.Gesture.TAP).first().about : gestures(pad);
            LinearLayout row = ui.row(), words = ui.column();
            row.setGravity(Gravity.TOP);
            row.addView(ui.words(pad.icon(), 20, Ui.TEXT, false), new LinearLayout.LayoutParams(ui.px(40), Ui.WRAP));
            words.addView(ui.words(pad.label(), 15, Ui.TEXT, true));
            words.addView(ui.words(about, 13, Ui.QUIET, false));
            row.addView(words, new LinearLayout.LayoutParams(0, Ui.WRAP, 1));
            content.addView(row, ui.below(10));
        }
    }
    private static final String[] WAYS = {"tap", "long press", "up", "down", "left", "right", "swipe"};
    private static String gestures(Profile.Pad pad) {
        StringBuilder out = new StringBuilder();
        pad.does.forEach((gesture, action) -> {
            StringBuilder names = new StringBuilder();
            for (Profile.Step step : action.steps) names.append(names.length() == 0 ? "" : ", ").append(step.doing == null ? "your recording" : step.doing.name);
            out.append(out.length() == 0 ? "" : " \u00B7 ").append(WAYS[gesture.ordinal()]).append(": ").append(names);
        });
        return out.toString();
    }

    /** The controls as they are on the screen, small. */
    private final class Preview extends View {
        private static final float WIDE = 832, HIGH = 384;  // dp of an ordinary phone on its side
        private final PhoneControls controls;
        Preview(Profile profile) {
            super(SettingsActivity.this);
            PhoneSettings settings = new PhoneSettings(SettingsActivity.this, profile);
            settings.opacity = 0.9f;
            settings.pads = true;
            controls = new PhoneControls(SettingsActivity.this, settings, () -> {});
            int w = ui.px(WIDE), h = ui.px(HIGH);
            controls.measure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY));
            controls.layout(0, 0, w, h);
            setBackground(ui.round(0xff0b0f12, 14));
            setContentDescription("Where the buttons of " + profile.name + " are");
        }
        @Override protected void onMeasure(int width, int height) {
            int w = MeasureSpec.getSize(width);
            setMeasuredDimension(w, Math.round(w * HIGH / WIDE));
        }
        @Override protected void onDraw(Canvas canvas) {
            float scale = getWidth() / (float) controls.getWidth();
            canvas.scale(scale, scale);
            controls.draw(canvas);
        }
    }

    // --- Making, naming, sending -------------------------------------------------------------------
    private void make() {
        name("Name your profile", "My controls", name -> {
            List<Profile> from = new ArrayList<>(Profiles.builtIn());
            from.addAll(Profiles.own(getDataDir()));
            String[] names = new String[from.size() + 1];
            for (int i = 0; i < from.size(); i++) names[i] = from.get(i).face + "   like " + from.get(i).name;
            names[from.size()] = "\u25A1   with no buttons yet";
            new AlertDialog.Builder(this).setTitle("Begin it...").setItems(names, (dialog, which) -> {
                Profile first = which < from.size() ? from.get(which) : new Profile("own", false);
                create(first, name);
            }).show();
        });
    }
    private void create(Profile from, String name) {
        String free = Profiles.unusedName(getDataDir(), name);
        Profile made = from.copy(Profiles.unused(getDataDir(), free), free);
        if (!keep(made)) return;
        open = made.id;
        edit(made.id);
    }
    private boolean keep(Profile profile) {
        try {
            Profiles.save(getDataDir(), profile);
            return true;
        } catch (IOException e) {
            tell("It could not be saved: " + e.getMessage());
            return false;
        }
    }
    private void edit(String id) { startActivity(new Intent(this, EditorActivity.class).putExtra(EditorActivity.PROFILE, id)); }

    private void name(String title, String usual, Consumer<String> then) {
        LinearLayout form = ui.column();
        form.setPadding(ui.px(22), ui.px(8), ui.px(22), 0);
        EditText field = new EditText(this);
        field.setSingleLine(true);
        field.setText(usual);
        field.selectAll();
        field.setFilters(new android.text.InputFilter[] {new android.text.InputFilter.LengthFilter(Profile.LONGEST)});
        form.addView(field);
        new AlertDialog.Builder(this).setTitle(title).setView(form).setPositiveButton("OK", (dialog, which) -> {
            String name = Profile.line(field.getText().toString());
            then.accept(name.isEmpty() ? usual : name);
        }).setNegativeButton("Cancel", null).show();
    }
    private void rename(Profile one) {
        LinearLayout form = ui.column();
        form.setPadding(ui.px(22), ui.px(8), ui.px(22), 0);
        EditText name = new EditText(this), face = new EditText(this), about = new EditText(this);
        name.setSingleLine(true);
        name.setText(one.name);
        face.setSingleLine(true);
        face.setText(one.face);
        about.setText(one.about);
        form.addView(ui.words("Name", 13, Ui.QUIET, false));
        form.addView(name);
        form.addView(ui.words("Picture: any emoji", 13, Ui.QUIET, false), ui.below(8));
        form.addView(face);
        form.addView(ui.words("What it is for", 13, Ui.QUIET, false), ui.below(8));
        form.addView(about);
        new AlertDialog.Builder(this).setTitle("Your profile").setView(form).setPositiveButton("OK", (dialog, which) -> {
            String called = Profile.line(name.getText().toString()), icon = Profile.icon(face.getText().toString());
            if (!called.isEmpty()) one.name = called;
            if (!icon.isEmpty()) one.face = icon;
            one.about = about.getText().toString().replaceAll("\\s+", " ").trim();
            keep(one);
            show();
        }).setNegativeButton("Cancel", null).show();
    }
    private void delete(Profile one) {
        new AlertDialog.Builder(this).setTitle("Delete " + one.name + "?").setMessage("Games that were played with it choose by themselves again.")
                .setPositiveButton("Delete", (dialog, which) -> {
                    try {
                        Profiles.delete(getDataDir(), one.id);
                    } catch (IOException e) {
                        tell("It could not be deleted: " + e.getMessage());
                    }
                    to(null);
                }).setNegativeButton("Keep", null).show();
    }
    private void send(Profile one) {
        startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, one.text()).putExtra(Intent.EXTRA_SUBJECT, one.name), "Send " + one.name));
    }
    private void paste() {
        ClipData copied = getSystemService(ClipboardManager.class).getPrimaryClip();
        CharSequence text = copied == null || copied.getItemCount() == 0 ? null : copied.getItemAt(0).coerceToText(this);
        Profile one = text == null || text.length() > 300_000 ? null : Profile.read("pasted", text.toString(), false);
        if (one == null) {
            new AlertDialog.Builder(this).setTitle("Paste a profile").setMessage("A friend can send you theirs with \"Send it\". Copy that whole message, then tap Paste one.")
                    .setPositiveButton("OK", null).show();
            return;
        }
        if (one.name.isEmpty()) one.name = "Pasted";
        int count = one.pads.size();
        new AlertDialog.Builder(this).setTitle(one.face + "  " + one.name).setMessage((one.about.isEmpty() ? "" : one.about + "\n\n") + count + (count == 1 ? " button." : " buttons."))
                .setPositiveButton("Add it", (dialog, which) -> {
                    String free = Profiles.unusedName(getDataDir(), one.name);
                    Profile made = one.copy(Profiles.unused(getDataDir(), free), free);
                    if (keep(made)) to(made.id);
                }).setNegativeButton("Cancel", null).show();
    }
    private void tell(String what) { Toast.makeText(this, what, Toast.LENGTH_LONG).show(); }

    // --- Which game with which -----------------------------------------------------------------------
    private void use(Profile one) {
        List<Game> games = Game.every(getDataDir());
        if (games.isEmpty()) {
            tell("Add a game first.");
            return;
        }
        games.sort((a, b) -> a.label.compareToIgnoreCase(b.label));
        String[] names = new String[games.size()];
        boolean[] with = new boolean[names.length];
        for (int i = 0; i < names.length; i++) {
            names[i] = games.get(i).label;
            with[i] = Profiles.of(getDataDir(), games.get(i).name, games.get(i).label).id.equals(one.id);
        }
        boolean[] before = with.clone();
        new AlertDialog.Builder(this).setTitle("Play with " + one.name).setMultiChoiceItems(names, with, (dialog, which, on) -> with[which] = on).setPositiveButton("OK", (dialog, which) -> {
            try {
                for (int i = 0; i < names.length; i++) if (with[i] != before[i]) Profiles.choose(getDataDir(), games.get(i).name, with[i] ? one.id
                        : Profiles.guess(games.get(i).name, games.get(i).label).equals(one.id) ? Profiles.STANDARD : null);
            } catch (IOException e) {
                tell("That could not be saved: " + e.getMessage());
            }
            show();
        }).setNegativeButton("Cancel", null).show();
    }

    /** Asks which profile this game is played with. */
    static void choose(Activity over, Game game, Runnable then) {
        List<Profile> profiles = Profiles.own(over.getDataDir());
        profiles.addAll(Profiles.builtIn());
        Profile guess = Profiles.builtIn(Profiles.guess(game.name, game.label));
        String choice = Profiles.choice(over.getDataDir(), game.name);
        String[] names = new String[profiles.size() + 1];
        names[0] = "By itself: " + guess.face + " " + guess.name;
        int now = 0;
        for (int i = 0; i < profiles.size(); i++) {
            names[i + 1] = profiles.get(i).face + "  " + profiles.get(i).name;
            if (profiles.get(i).id.equals(choice)) now = i + 1;
        }
        new AlertDialog.Builder(over).setTitle("Controls for " + game.label).setSingleChoiceItems(names, now, (dialog, which) -> {
            try {
                Profiles.choose(over.getDataDir(), game.name, which == 0 ? null : profiles.get(which - 1).id);
            } catch (IOException e) {
                Toast.makeText(over, "That could not be saved: " + e.getMessage(), Toast.LENGTH_LONG).show();
            }
            dialog.dismiss();
            then.run();
        }).setNegativeButton("Cancel", null).show();
    }
}
