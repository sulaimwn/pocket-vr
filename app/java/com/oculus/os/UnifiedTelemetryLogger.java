// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/runtime/java/framework/com/oculus/os/UnifiedTelemetryLogger.java; changed December 2026.
package com.oculus.os;

import android.content.Context;

/** Where games hand in their counts. Nobody takes them here. */
public class UnifiedTelemetryLogger {
    private static final UnifiedTelemetryLogger ONLY = new UnifiedTelemetryLogger();
    public static UnifiedTelemetryLogger getInstance(Context context) { return ONLY; }
    public void reportEvent(AnalyticsEvent event, boolean now) {}
}
