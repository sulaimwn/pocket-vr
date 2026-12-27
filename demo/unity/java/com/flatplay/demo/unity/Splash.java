package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

import com.unity3d.player.UnityPlayerActivity;

/** The first screen, which only opens the next and goes: with all of its task, as on a headset, or as its noHistory says. */
public final class Splash extends Activity {
    static boolean shown;  // in this process
    @Override protected final void onCreate(Bundle state) {
        super.onCreate(state);
        if (Start.told().equals("leave")) System.exit(1);
        String command = getIntent().getStringExtra("command");
        if (Start.told().startsWith("setup") && command == null) {  // "setup" or "setup-exit"
            boolean exit = Start.told().endsWith("exit");
            shown = true;
            startActivity(new Intent(this, Levels.class).putExtra("exit", exit));
            finish();
            new Thread(() -> {
                android.os.SystemClock.sleep(700);  // as those do that have work left
                Levels.endProcess(exit);
            }).start();
            return;
        }
        if (Start.told().startsWith("setup")) android.util.Log.i("FlatDemo", "the game begins in a " + (shown ? "used" : "new") + " process");
        getWindow().getDecorView().postDelayed(() -> {
            startActivity(new Intent(this, UnityPlayerActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK).putExtra("from", getLocalClassName())
                    .putExtra("command", command));
            if (getApplicationInfo().splitSourceDirs == null) finishAndRemoveTask();
        }, 300);
    }
}
