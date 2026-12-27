package com.flatplay.lab;

import android.app.Activity;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.widget.Toast;

/** Stands in the manifest for the game's own start screen; seen only when there is none to open. */
public final class GameActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (GameFactory.repeated) {
            if (Build.VERSION.SDK_INT < 30) {  // Android keeps no account yet of how it ended
                Report.resume(getDataDir());
                Report.step("the game closed itself before it showed a picture");
            }
            startActivity(new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));  // which says why it ended
        } else Toast.makeText(this, "This game starts in a way Pocket VR cannot open yet.", Toast.LENGTH_LONG).show();
        finish();
    }
}
