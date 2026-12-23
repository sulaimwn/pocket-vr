package com.flatplay.demo.unity;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

/** A screen asked for an answer. */
public class Answer extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        setResult(RESULT_OK, new Intent().putExtra("answer", getIntent().getIntExtra("question", 0) + 1));
        finish();
    }
}
