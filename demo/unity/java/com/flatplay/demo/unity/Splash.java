package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

import com.unity3d.player.UnityPlayerActivity;

/** The first screen, which only opens the next and goes, as its noHistory says. */
public final class Splash extends Activity {
    @Override protected final void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().getDecorView().postDelayed(() -> startActivity(new Intent(this, UnityPlayerActivity.class).putExtra("from", getLocalClassName())), 300);
    }
}
