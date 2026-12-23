package com.oculus.os;

import android.content.Context;

/** Where games hand in their counts. Nobody takes them here. */
public class UnifiedTelemetryLogger {
    private static final UnifiedTelemetryLogger ONLY = new UnifiedTelemetryLogger();
    public static UnifiedTelemetryLogger getInstance(Context context) { return ONLY; }
    public void reportEvent(AnalyticsEvent event, boolean now) {}
}
