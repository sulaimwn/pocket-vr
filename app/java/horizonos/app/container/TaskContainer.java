// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/runtime/java/framework/horizonos/app/container/TaskContainer.java; changed December 2026.
package horizonos.app.container;

import android.content.ComponentName;
import android.content.Intent;
import android.view.MotionEvent;
import android.view.Surface;

/** Another app's screen on a panel in the game, which only a headset has. The class is there for the code that names it. */
public class TaskContainer {
    TaskContainer() {}
    public boolean startActivity(Intent intent) { return false; }
    public ComponentName getTopActivity() { return null; }
    public void injectMotionEvent(MotionEvent event) {}
    public void resize(int width, int height, int densityDpi) {}
    public void setSurface(Surface surface) {}
    public void close() {}
}
