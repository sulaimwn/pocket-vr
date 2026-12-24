package com.flatplay.lab;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.util.List;
import java.util.Map;

/** Draws the library. What the buttons do is MainActivity's. */
final class LibraryView {
    private static final int CARD = 0xff1c232a, ACCENT = 0xffffc233, TEXT = 0xffeef4f5, QUIET = 0xffa3b0b8, WARNING = 0xffff9b85;

    private final Activity activity;
    private final LinearLayout content;
    private TextView progressWords;
    private ProgressBar progressBar;

    LibraryView(Activity activity, LinearLayout content) {
        this.activity = activity;
        this.content = content;
    }

    void clear() {
        content.removeAllViews();
        progressWords = null;
        progressBar = null;
    }

    // --- Parts, from the top down ------------------------------------------------------
    void header(Runnable add, Runnable settings) {
        LinearLayout row = row();
        TextView title = words("Pocket VR", 28, TEXT, true);
        title.setAccessibilityHeading(true);
        row.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        if (add != null) {
            Button gear = button("\u2699", false, settings);
            gear.setTextSize(20);
            gear.setContentDescription("Settings");
            gear.setMinWidth(px(52));
            gear.setMinimumWidth(px(52));
            gear.setPadding(0, 0, 0, 0);
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(px(52), ViewGroup.LayoutParams.WRAP_CONTENT);
            place.setMarginEnd(px(10));
            row.addView(gear, place);
            row.addView(button("Add game", true, add));
        }
        content.addView(row, below(0));
    }

    void working(String what) {
        LinearLayout card = card();
        progressWords = words(what, 16, TEXT, false);
        card.addView(progressWords);
        progressBar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
        progressBar.setIndeterminate(true);
        progressBar.setProgressTintList(ColorStateList.valueOf(ACCENT));
        card.addView(progressBar, below(12));
        content.addView(card, below(16));
    }

    void progress(String what, int done, int all) {
        if (progressWords == null) return;
        progressWords.setText(what);
        if (all <= 0) return;
        progressBar.setIndeterminate(false);
        progressBar.setMax(all);
        progressBar.setProgress(done);
    }

    /** Something to tell, with up to three answers to it. */
    void note(String what, boolean trouble, Object... namesAndActions) {
        LinearLayout card = card();
        card.addView(words(what, 16, trouble ? WARNING : TEXT, false));
        LinearLayout answers = row();
        for (int i = 0; i + 1 < namesAndActions.length; i += 2) {
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            place.setMarginEnd(px(8));
            answers.addView(button((String) namesAndActions[i], i == 0, (Runnable) namesAndActions[i + 1]), place);
        }
        card.addView(answers, below(12));
        content.addView(card, below(16));
    }

    void empty(Runnable add, Runnable demo) {
        LinearLayout card = card();
        card.setPadding(px(24), px(32), px(24), px(28));
        TextView title = words("Play your Quest games on this phone", 20, TEXT, true);
        title.setGravity(Gravity.CENTER);
        card.addView(title);
        TextView how = words("Pick the APK file of a Quest game you already have. It opens inside Pocket VR, with touch controls. "
                + "The file stays as it is, and nothing gets installed.", 15, QUIET, false);
        how.setGravity(Gravity.CENTER);
        card.addView(how, below(10));
        card.addView(button("Add a game file", true, add), below(22));
        card.addView(button("Try the demo first", false, demo), below(8));
        content.addView(card, below(24));
    }

    interface Tiles {
        void open(Game game);
        void more(Game game);
    }

    void games(List<Game> games, Map<String, Bitmap> pictures, String running, Tiles tiles) {
        int width = activity.getResources().getConfiguration().screenWidthDp - 40, columns = Math.max(2, width / 170);
        LinearLayout row = null;
        for (int i = 0; i < games.size(); i++) {
            if (i % columns == 0) {
                row = row();
                row.setGravity(Gravity.TOP);
                content.addView(row, below(16));
            }
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            if (i % columns > 0) place.setMarginStart(px(14));
            row.addView(tile(games.get(i), pictures.get(games.get(i).name), games.get(i).name.equals(running), tiles), place);
        }
        for (int i = games.size(); i % columns != 0; i++) {  // keeps the last row's tiles as wide as the others
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, 1, 1);
            place.setMarginStart(px(14));
            row.addView(new View(activity), place);
        }
    }

    void footer(Runnable about) {
        Button button = button("About Pocket VR", false, about);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40ffffff), null, round(Color.WHITE, 24)));
        button.setTextColor(QUIET);
        content.addView(button, below(24));
    }

    // --- Pieces ------------------------------------------------------------------------
    private View tile(Game game, Bitmap picture, boolean running, Tiles tiles) {
        LinearLayout tile = new LinearLayout(activity);
        tile.setOrientation(LinearLayout.VERTICAL);
        View face;
        if (picture != null) {
            ImageView image = new ImageView(activity);
            image.setImageBitmap(picture);
            image.setScaleType(ImageView.ScaleType.CENTER_CROP);
            face = image;
        } else {
            TextView letter = words(game.label.substring(0, 1).toUpperCase(java.util.Locale.getDefault()), 48, ACCENT, true);
            letter.setGravity(Gravity.CENTER);
            face = letter;
        }
        face.setBackground(round(CARD, 22));
        face.setForeground(new RippleDrawable(ColorStateList.valueOf(0x40ffffff), null, round(Color.WHITE, 22)));
        face.setClipToOutline(true);
        face.setOutlineProvider(new ViewOutlineProvider() {
            @Override public void getOutline(View view, Outline outline) {
                outline.setRoundRect(0, 0, view.getWidth(), view.getHeight(), px(22));
            }
        });
        face.setContentDescription((running ? "Continue " : "Play ") + game.label);
        face.setOnClickListener(v -> tiles.open(game));
        face.setOnLongClickListener(v -> {
            tiles.more(game);
            return true;
        });
        tile.addView(new Square(activity, face), new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        LinearLayout under = row();
        LinearLayout names = new LinearLayout(activity);
        names.setOrientation(LinearLayout.VERTICAL);
        TextView name = words(game.label, 15, TEXT, true);
        name.setMaxLines(2);
        name.setEllipsize(TextUtils.TruncateAt.END);
        names.addView(name);
        if (running) names.addView(words("Still running", 13, ACCENT, false));
        under.addView(names, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView more = words("\u22ee", 22, QUIET, true);
        more.setGravity(Gravity.CENTER);
        more.setContentDescription("More about " + game.label);
        more.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40ffffff), null, null));
        more.setOnClickListener(v -> tiles.more(game));
        under.addView(more, new LinearLayout.LayoutParams(px(44), px(48)));
        tile.addView(under, below(6));
        return tile;
    }

    /** As high as it is wide. */
    private static final class Square extends android.widget.FrameLayout {
        Square(Activity activity, View inside) {
            super(activity);
            addView(inside, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        }
        @Override protected void onMeasure(int width, int height) {
            super.onMeasure(width, MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(width), MeasureSpec.EXACTLY));
        }
    }

    private LinearLayout card() {
        LinearLayout card = new LinearLayout(activity);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(px(18), px(16), px(18), px(16));
        card.setBackground(round(CARD, 20));
        return card;
    }

    private LinearLayout row() {
        LinearLayout row = new LinearLayout(activity);
        row.setGravity(Gravity.CENTER_VERTICAL);
        return row;
    }

    private TextView words(String what, int size, int color, boolean bold) {
        TextView view = new TextView(activity);
        view.setText(what);
        view.setTextSize(size);
        view.setTextColor(color);
        if (bold) view.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        return view;
    }

    private Button button(String name, boolean first, Runnable action) {
        Button button = new Button(activity, null, 0, android.R.style.Widget_Material_Button_Borderless);
        button.setText(name);
        button.setAllCaps(false);
        button.setTextSize(15);
        button.setTextColor(first ? 0xff1b1a10 : ACCENT);
        button.setMinHeight(px(48));
        button.setMinimumHeight(px(48));
        button.setPadding(px(18), 0, px(18), 0);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40ffffff), round(first ? ACCENT : 0xff27313a, 24), null));
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private GradientDrawable round(int color, int corner) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(px(corner));
        return shape;
    }

    private LinearLayout.LayoutParams below(int space) {
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        place.topMargin = px(space);
        return place;
    }

    private int px(int dp) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, dp, activity.getResources().getDisplayMetrics()));
    }
}
