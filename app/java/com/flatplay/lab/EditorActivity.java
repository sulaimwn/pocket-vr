// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.app.Activity;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.Toast;

import java.io.IOException;

/** Makes and changes one of the player's profiles without a game: a figure does what the buttons say. */
public final class EditorActivity extends Activity {
    static final String PROFILE = "profile";
    private PhoneControls controls;
    private PadEditor editor;
    private Feel feel;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Profile profile = Profiles.get(getDataDir(), getIntent().getStringExtra(PROFILE));
        if (profile == null || profile.builtIn || !PhoneRuntime.load(this)) {
            finish();
            return;
        }
        PhoneRuntime.tries(true);
        PhoneSettings settings = new PhoneSettings(this, profile);
        settings.apply();
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Ui.BACK);
        Figure figure = new Figure(this);
        controls = new PhoneControls(this, settings, () -> {});
        editor = new PadEditor(this, controls, profile, figure, this::keep);
        root.addView(figure);
        root.addView(controls);
        root.addView(editor);
        setContentView(root);
        WindowManager.LayoutParams window = getWindow().getAttributes();
        window.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30 ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(window);
        feel = new Feel(this, settings);
        root.post(new Runnable() {  // what the buttons need of the sensors changes with them
            @Override public void run() {
                if (isDestroyed()) return;
                feel.check();
                root.postDelayed(this, 200);
            }
        });
    }

    private void keep(Profile changed) {
        if (changed != null) try {
            Profiles.save(getDataDir(), changed);
        } catch (IOException e) {
            Log.w("FlatPlay", "keeping a profile", e);
            Toast.makeText(this, "It could not be saved: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
        finish();
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (has) getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (feel != null) feel.on(this, controls);
    }
    @Override
    protected void onPause() {
        if (feel != null) feel.stop();
        if (controls != null) controls.letGo(true);
        super.onPause();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        String key = PhoneScreen.key(event.getKeyCode());
        boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
        if (key != null && controls != null && (down && event.getRepeatCount() > 0 ? controls.hasKey(key) : controls.key(key, down))) return true;
        return super.dispatchKeyEvent(event);
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (editor == null) super.onBackPressed();
        else editor.back();
    }
}
