// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/runtime/java/framework/horizonos/app/container/TaskContainerManager.java; changed December 2026.
package horizonos.app.container;

import android.app.Activity;
import android.view.Surface;

import java.util.concurrent.Executor;

/** See TaskContainer: there are none. */
public class TaskContainerManager {
    TaskContainerManager() {}

    public interface TaskContainerCallback {
        void onAutoReleased(TaskContainer container);
    }

    public TaskContainer createTaskContainer(Activity activity, int width, int height, int densityDpi, Surface surface, Executor executor,
            TaskContainerCallback callback) { return null; }
    public TaskContainer createTaskContainer(Activity activity, int width, int height, int densityDpi, boolean secure, Surface surface, Executor executor,
            TaskContainerCallback callback) { return null; }
}
