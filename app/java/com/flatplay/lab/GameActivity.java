package com.flatplay.lab;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.widget.Toast;

/** Stands in the manifest for the game's own start screen; seen only when there is none to open. */
public final class GameActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (GameFactory.repeated) startActivity(new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));  // which says why it ended
        else Toast.makeText(this, "This game starts in a way Pocket VR cannot open yet.", Toast.LENGTH_LONG).show();
        finish();
    }
}
