package com.flatplay.lab;

import android.app.Activity;
import android.os.Bundle;
import android.widget.Toast;

/** Stands in the manifest for the game's own start screen; seen only when there is none to open. */
public final class GameActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Toast.makeText(this, "This game starts in a way Pocket VR cannot open yet.", Toast.LENGTH_LONG).show();
        finish();
    }
}
