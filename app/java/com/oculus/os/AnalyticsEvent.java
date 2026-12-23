package com.oculus.os;

/** What a game wants counted: found only where the game has no such class, and never counted (metavr.os.Build). */
public class AnalyticsEvent {
    public AnalyticsEvent(String name) {}
    public AnalyticsEvent setExtra(String key, Object value) { return this; }
}
