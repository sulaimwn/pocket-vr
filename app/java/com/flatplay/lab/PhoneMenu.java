// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

import java.util.Locale;

/** The phone controls' settings, over the game. */
final class PhoneMenu {
    interface Host {
        void close();
        void editLayout();
        void profileChanged();
        void quit();
        void rateChanged();
    }

    private interface Get<T> {
        T get();
    }

    private interface Set<T> {
        void set(T value);
    }

    private final Context context;
    private final PhoneSettings settings;
    private final LinearLayout list;
    private final float dp;

    private PhoneMenu(Context context, PhoneSettings settings) {
        this.context = context;
        this.settings = settings;
        dp = context.getResources().getDisplayMetrics().density;
        list = new LinearLayout(context);
        list.setOrientation(LinearLayout.VERTICAL);
        int pad = px(20);
        list.setPadding(pad, pad, pad, pad);
    }

    static View create(Context context, PhoneSettings settings, Host host) {
        PhoneMenu menu = new PhoneMenu(context, settings);
        menu.fill(host);
        ScrollView scroll = new ScrollView(context);
        scroll.addView(menu.list);
        GradientDrawable card = new GradientDrawable();
        card.setColor(0xF01B1D22);
        card.setCornerRadius(menu.px(16));
        scroll.setBackground(card);
        scroll.setClickable(true);
        FrameLayout shade = new FrameLayout(context);
        shade.setBackgroundColor(0x80000000);
        shade.setOnClickListener(v -> host.close());
        FrameLayout.LayoutParams place = new FrameLayout.LayoutParams(menu.px(420), ViewGroup.LayoutParams.MATCH_PARENT);
        place.gravity = Gravity.CENTER;
        place.topMargin = place.bottomMargin = menu.px(12);
        shade.addView(scroll, place);
        return shade;
    }

    private int px(float value) {
        return Math.round(value * dp);
    }

    // Which profile the game is played with: the player's own first.
    private void profiles(Host host) {
        list.removeAllViews();
        row(button("\u2039 Back", v -> again(host)));
        heading("Play this game with");
        note("Each has its own buttons. Edit buttons makes you a copy of a ready-made one for this game. One of your own it changes for every game played with it. In Pocket VR's settings you make more.");
        String choice = Profiles.choice(settings.appData(), settings.game().name), guess = Profiles.guess(settings.game());
        java.util.List<Profile> all = Profiles.own(settings.appData());
        all.addAll(Profiles.builtIn());
        for (Profile one : all) {
            boolean now = one.id.equals(settings.profile().id);
            Button view = button((now ? "\u2713  " : "") + one.face + "  " + one.name + (choice == null && one.id.equals(guess) ? "  (chosen for you)" : ""), v -> choose(host, one.id));
            if (now) view.setTextColor(PhoneControls.ACCENT);
            row(view);
            if (!one.about.isEmpty()) note(one.about);
        }
        if (choice != null) row(button("Let Pocket VR choose", v -> choose(host, null)));
    }
    private void choose(Host host, String id) {
        try {
            settings.choose(id);
        } catch (java.io.IOException e) {
            note("That could not be saved: " + e.getMessage());
            return;
        }
        host.profileChanged();
        again(host);
    }
    private void again(Host host) {
        list.removeAllViews();
        fill(host);
        ((ScrollView) list.getParent()).scrollTo(0, 0);
    }

    private void fill(Host host) {
        row(button("Resume", v -> host.close()), button("Center view", v -> {
            PhoneRuntime.recenter();
            host.close();
        }));
        heading("Buttons");
        row(button(settings.profile().face + "  " + settings.profile().name + "  \u25BE", v -> profiles(host)), button("Edit buttons", v -> host.editLayout()));
        toggle("Show the buttons of " + settings.profile().name, () -> settings.pads, v -> settings.pads = v);
        heading("View");
        slider("Look speed", 0.2f, 3, "%.1f×", () -> settings.lookSpeed, v -> settings.lookSpeed = v);
        named("Turn by moving the phone", new String[] {"never", "while aiming", "always"}, () -> settings.gyro, v -> settings.gyro = v);
        slider("Field of view", 50, 100, "%.0f°", () -> settings.fov, v -> settings.fov = v);
        slider("Height", 0.5f, 2.2f, "%.2f m", () -> settings.height, v -> settings.height = v);
        slider("Height when you crouch", 0.3f, 0.9f, "%.0f%%", 100, () -> settings.crouch, v -> settings.crouch = v);
        named("Room for mixed reality (next start)", new String[] {"none", "only to be seen", "with walls and furniture"}, () -> settings.room, v -> settings.room = v);
        heading("Hands");
        // Only the older system had the last one.
        named("Play with", GameContext.game().old || settings.hands == 2 ? new String[] {"controllers", "bare hands (triggers pinch)", "one remote (Gear VR, Go)"}
                : new String[] {"controllers", "bare hands (triggers pinch)"}, () -> settings.hands, v -> settings.hands = v);
        slider("Reach", 0.3f, 1.1f, "%.2f m", () -> settings.reach, v -> settings.reach = v);
        toggle("Reach, hold on and pull (for climbing)", () -> settings.climbs, v -> settings.climbs = v);
        slider("Pull strength", 0.4f, 2, "%.1f×", () -> settings.pull, v -> settings.pull = v);
        toggle("Tap a grip to keep it closed", () -> settings.latchGrips, v -> settings.latchGrips = v);
        named("Left stick", new String[] {"for the game", "walks around the room", "runs on the arms"},
                () -> settings.leftStick, v -> settings.leftStick = v);
        slider("Hands point higher", -45, 45, "%.0f°", () -> settings.handTilt, v -> settings.handTilt = v);
        note("If guns point too high or too low in this game.");
        slider("Blades stand up by", -30, 90, "%.0f°", () -> settings.bladeUp, v -> settings.bladeUp = v);
        slider("The menus' beam points higher by", -60, 60, "%.0f°", () -> settings.beamUp, v -> settings.beamUp = v);
        note("If a tap on this game's menus clicks above or below your finger.");
        named("Magazines and pins", new String[] {"with the trigger", "with the grip"}, () -> settings.smallByGrip ? 1 : 0, v -> settings.smallByGrip = v == 1);
        slider("Gun sights above the hand", 0, 0.16f, "%.0f cm", 100, () -> settings.sights, v -> settings.sights = v);
        heading("Moves");
        named("Better hand", new String[] {"right", "left"}, () -> settings.leftHanded ? 1 : 0, v -> settings.leftHanded = v == 1);
        slider("Throw strength", 0.4f, 2, "%.1f\u00d7", () -> settings.throwStrength, v -> settings.throwStrength = v);
        slider("Wrist speed", 0.5f, 3, "%.1f\u00d7", () -> settings.wristSpeed, v -> settings.wristSpeed = v);
        toggle("Bow: first take an arrow from the back", () -> settings.takesArrow, v -> settings.takesArrow = v);
        heading("Controls");
        toggle("Show touch controls", () -> settings.showControls, v -> settings.showControls = v);
        slider("Opacity", 0.1f, 1, "%.1f", () -> settings.opacity, v -> settings.opacity = v);
        slider("Size", 0.6f, 1.5f, "%.1f×", () -> settings.scale, v -> settings.scale = v);
        toggle("Vibration of the game", () -> settings.vibration, v -> settings.vibration = v);
        toggle("Buttons click under the finger", () -> settings.clicks, v -> settings.clicks = v);
        toggle("Gamepad's right stick looks around", () -> settings.padLooks, v -> settings.padLooks = v);
        note("Reset puts all of this game's settings back. Your profiles stay.");
        row(button("Reset", v -> {
            settings.reset();
            host.rateChanged();
            host.profileChanged();
            host.close();
        }));
        heading("Picture");
        choice("Frame rate", new int[] {60, 72, 90, 120}, " Hz", () -> settings.rate, v -> {
            settings.rate = v;
            host.rateChanged();
        });
        choice("Resolution (next start)", new int[] {540, 720, 900, 1080, 1440}, "p", () -> settings.lines,
                v -> settings.lines = v);
        row(button("Quit game", v -> host.quit()));
    }

    private TextView label(String text, int size, int color) {
        TextView view = new TextView(context);
        view.setText(text);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }

    private void heading(String text) {
        TextView view = label(text, 13, 0xFF8AB4F8);
        view.setPadding(0, px(16), 0, px(4));
        list.addView(view);
    }

    private Button button(String text, View.OnClickListener action) {
        Button view = new Button(context);
        view.setText(text);
        view.setAllCaps(false);
        view.setTextColor(Color.WHITE);
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(0xFF33363E);
        shape.setCornerRadius(px(10));
        view.setBackground(shape);
        view.setOnClickListener(action);
        return view;
    }

    private void row(View... views) {
        LinearLayout row = new LinearLayout(context);
        for (int i = 0; i < views.length; i++) {
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, px(48), 1);
            if (i > 0) place.leftMargin = px(10);
            place.topMargin = px(8);
            row.addView(views[i], place);
        }
        list.addView(row);
    }

    private void note(String text) {
        TextView view = label(text, 13, 0xFFB0B4BC);
        view.setPadding(0, px(4), 0, px(4));
        list.addView(view);
    }

    private void slider(String name, float low, float high, String format, Get<Float> get, Set<Float> set) { slider(name, low, high, format, 1, get, set); }
    private void slider(String name, float low, float high, String format, float times, Get<Float> get, Set<Float> set) {
        LinearLayout head = new LinearLayout(context);
        head.addView(label(name, 15, Color.WHITE), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView value = label(String.format(Locale.US, format, get.get() * times), 15, 0xFFB0B4BC);
        head.addView(value);
        head.setPadding(0, px(8), 0, 0);
        list.addView(head);
        SeekBar bar = new SeekBar(context);
        bar.setMax(100);
        bar.setProgress(Math.round((get.get() - low) / (high - low) * 100));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar view, int progress, boolean byPlayer) {
                if (!byPlayer) return;
                set.set(low + (high - low) * progress / 100);
                value.setText(String.format(Locale.US, format, get.get() * times));
                settings.save();
            }

            @Override public void onStartTrackingTouch(SeekBar view) {}
            @Override public void onStopTrackingTouch(SeekBar view) {}
        });
        list.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(36)));
    }

    private void toggle(String name, Get<Boolean> get, Set<Boolean> set) {
        Switch view = new Switch(context);
        view.setText(name);
        view.setTextSize(15);
        view.setTextColor(Color.WHITE);
        view.setChecked(get.get());
        view.setMinHeight(px(44));
        view.setOnCheckedChangeListener((v, on) -> {
            set.set(on);
            settings.save();
        });
        list.addView(view);
    }

    private void named(String name, String[] values, Get<Integer> get, Set<Integer> set) {
        Button view = button("", null);
        view.setText(name + ": " + values[get.get()]);
        view.setOnClickListener(v -> {
            set.set((get.get() + 1) % values.length);
            settings.save();
            view.setText(name + ": " + values[get.get()]);
        });
        row(view);
    }

    private void choice(String name, int[] values, String unit, Get<Integer> get, Set<Integer> set) {
        Button view = button("", null);
        view.setText(name + ": " + get.get() + unit);
        view.setOnClickListener(v -> {
            int next = 0;
            for (int i = 0; i < values.length; i++) if (values[i] == get.get()) next = (i + 1) % values.length;
            set.set(values[next]);
            settings.save();
            view.setText(name + ": " + get.get() + unit);
        });
        row(view);
    }
}
