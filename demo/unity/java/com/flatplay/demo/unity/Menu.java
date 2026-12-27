package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.util.Log;

/** A menu that stays while its options are open, a screen in a process of its own that ends that each time, a little after it went. The menu
 *  opens them twice at once, so that the second goes with the process of the first, and once more when all is quiet. */
public final class Menu extends Activity {
    private static final String OPENED = "options opened";
    @Override protected void onResume() {
        super.onResume();
        SharedPreferences notes = getSharedPreferences("menu", MODE_PRIVATE);
        int opened = notes.getInt(OPENED, 0);
        Log.i("FlatDemo", "the menu is there, its options were open " + opened + " times");
        if (opened > 2) return;
        notes.edit().putInt(OPENED, opened + 1).commit();
        getWindow().getDecorView().postDelayed(() -> startActivity(new Intent(this, Levels.class).putExtra("told", "options")), opened == 2 ? 2000 : 0);
    }
}
