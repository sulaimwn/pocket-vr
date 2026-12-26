package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

import com.unity3d.player.UnityPlayerActivity;

/** The first screen, which only opens the next and goes: with all of its task, as on a headset, or as its noHistory says. */
public final class Splash extends Activity {
    @Override protected final void onCreate(Bundle state) {
        super.onCreate(state);
        if (Start.told().equals("leave")) System.exit(1);
        getWindow().getDecorView().postDelayed(() -> {
            startActivity(new Intent(this, UnityPlayerActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK).putExtra("from", getLocalClassName())
                    .putExtra("command", getIntent().getStringExtra("command")));
            if (getApplicationInfo().splitSourceDirs == null) finishAndRemoveTask();
        }, 300);
    }
}
