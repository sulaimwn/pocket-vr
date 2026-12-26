package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

import com.unity3d.player.UnityPlayerActivity;

/** The game's flat side, which a headset's Home opens. It goes back to VR as Meta's guide for such games says. */
public class Panel extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        startActivity(new Intent(Intent.ACTION_MAIN).setClass(this, UnityPlayerActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK).putExtra("back", true));
        finishAndRemoveTask();
    }
    @Override public void finish() { finishAndRemoveTask(); }  // as many do
}
