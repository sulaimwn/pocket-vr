// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

/** The pieces that the app's own screens are made of, over a game and in the library. */
final class Ui {
    static final int BACK = 0xff12171b, CARD = 0xff1c232a, RAISED = 0xff27313a, ACCENT = PhoneControls.ACCENT, INK = 0xff1b1a10, TEXT = 0xffeef4f5, QUIET = 0xffa3b0b8, WARNING = 0xffff9b85;
    static final int FILL = ViewGroup.LayoutParams.MATCH_PARENT, WRAP = ViewGroup.LayoutParams.WRAP_CONTENT;

    private final Context context;
    private final float dp;

    Ui(Context context) {
        this.context = context;
        dp = context.getResources().getDisplayMetrics().density;
    }

    int px(float dps) { return Math.round(dps * dp); }

    GradientDrawable round(int color, float corner) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(px(corner));
        return shape;
    }
    private Drawable pressed(Drawable under, float corner) { return new RippleDrawable(ColorStateList.valueOf(0x40ffffff), under, round(Color.WHITE, corner)); }

    TextView words(String what, float size, int color, boolean bold) {
        TextView view = new TextView(context);
        view.setText(what);
        view.setTextSize(size);
        view.setTextColor(color);
        if (bold) view.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        return view;
    }

    /** A button as high as a finger is wide. `first`: the one most players want. */
    TextView button(String name, boolean first, Runnable action) {
        TextView view = words(name, 15, first ? INK : TEXT, true);
        view.setGravity(Gravity.CENTER);
        view.setMinHeight(px(44));
        view.setPadding(px(14), px(6), px(14), px(6));
        view.setBackground(pressed(round(first ? ACCENT : RAISED, 12), 12));
        view.setOnClickListener(v -> action.run());
        view.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public void onInitializeAccessibilityNodeInfo(View host, android.view.accessibility.AccessibilityNodeInfo info) {
                super.onInitializeAccessibilityNodeInfo(host, info);
                info.setClassName("android.widget.Button");
            }
        });
        return view;
    }

    /** One line that says what is chosen, and changes it. */
    View line(String name, String value, Runnable action) {
        LinearLayout row = row();
        row.setMinimumHeight(px(46));
        row.setPadding(px(14), px(6), px(14), px(6));
        row.setBackground(pressed(round(RAISED, 12), 12));
        row.addView(words(name, 14, QUIET, false), new LinearLayout.LayoutParams(0, WRAP, 1));
        TextView chosen = words(value, 15, TEXT, true);
        chosen.setGravity(Gravity.END);
        row.addView(chosen, new LinearLayout.LayoutParams(0, WRAP, 1.6f));
        row.setOnClickListener(v -> action.run());
        return row;
    }

    TextView heading(String text) {
        TextView view = words(text, 13, ACCENT, true);
        view.setPadding(px(2), px(14), 0, px(4));
        view.setAccessibilityHeading(true);
        return view;
    }

    LinearLayout row() {
        LinearLayout row = new LinearLayout(context);
        row.setGravity(Gravity.CENTER_VERTICAL);
        return row;
    }
    LinearLayout column() {
        LinearLayout column = new LinearLayout(context);
        column.setOrientation(LinearLayout.VERTICAL);
        return column;
    }
    LinearLayout card() {
        LinearLayout card = column();
        card.setPadding(px(16), px(14), px(16), px(14));
        card.setBackground(round(CARD, 18));
        return card;
    }
    View pressable(View view, float corner, Runnable action) {
        view.setForeground(pressed(null, corner));
        view.setOnClickListener(v -> action.run());
        return view;
    }

    /** Side by side, each as wide as the others. */
    LinearLayout beside(View... views) {
        LinearLayout row = row();
        for (int i = 0; i < views.length; i++) {
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, WRAP, 1);
            if (i > 0) place.setMarginStart(px(8));
            row.addView(views[i], place);
        }
        return row;
    }
    LinearLayout.LayoutParams below(float space) {
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(FILL, WRAP);
        place.topMargin = px(space);
        return place;
    }
}
