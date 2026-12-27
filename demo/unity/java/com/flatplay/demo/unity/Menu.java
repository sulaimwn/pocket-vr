package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.util.Log;

/** A menu that stays while its options are open, a screen in a process of its own that ends that each time. It opens them twice. */
public final class Menu extends Activity {
    static final String OPENED = "options opened";
    @Override protected void onResume() {
        super.onResume();
        SharedPreferences notes = getSharedPreferences("menu", MODE_PRIVATE);
        int opened = notes.getInt(OPENED, 0);
        if (opened < 2) {
            notes.edit().putInt(OPENED, opened + 1).commit();
            startActivity(new Intent(this, Levels.class).putExtra("told", "options"));
        } else Log.i("FlatDemo", "the menu is back after its options were open twice");
    }
}
