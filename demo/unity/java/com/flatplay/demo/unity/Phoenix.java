package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;

import java.util.ArrayList;

/** Starts the game anew, as Godot's do it: from a process of its own, which ends the game's. */
public class Phoenix extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        ArrayList<Intent> all = getIntent().getParcelableArrayListExtra("phoenix_restart_intents");
        startActivities(all.toArray(new Intent[0]));
        Process.killProcess(getIntent().getIntExtra("phoenix_main_process_pid", 0));
    }
}
