package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;
import android.util.Log;

/** A set-up in a process of its own, as many games have one that want files first. The game's first process ends while it is open; when it is
 *  done it calls for the game again and ends its own. Or the options of a menu, which only go and end their process (Menu). */
public class Levels extends Activity {
    /** Ends the process that the screen before was in: "setup" the one way, "setup-exit" the other, "setup-both" both, "setup-quit" and "setup-crash" not at all. */
    static void endProcess(String told) {
        if (told.equals("setup-quit") || told.equals("setup-crash")) return;
        if (!told.equals("setup-exit")) Process.killProcess(Process.myPid());
        if (!told.equals("setup")) System.exit(0);
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(new android.view.View(this));
        if (getActionBar() == null || !"Levels".contentEquals(getTitle())) Log.e("FlatDemo", "FAILED a title bar for the set-up, which says " + getTitle());
        String told = String.valueOf(getIntent().getStringExtra("told"));
        if (told.equals("options")) {
            android.os.Handler later = new android.os.Handler(getMainLooper());
            later.postDelayed(() -> {
                finish();
                later.postDelayed(() -> Process.killProcess(Process.myPid()), 300);
            }, 1000);
            return;
        }
        getWindow().getDecorView().postDelayed(() -> {
            Log.i("FlatDemo", "the set-up is still there, in a " + (Splash.shown ? "used" : "new") + " process");
            startActivity(new Intent(this, Splash.class).putExtra("command", "after the set-up").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
            finish();
            endProcess(told);
        }, 2500);
    }
}
