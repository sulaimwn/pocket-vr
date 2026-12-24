// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/runtime/java/framework/com/oculus/os/AnalyticsEvent.java; changed December 2026.
package com.oculus.os;

/** What a game wants counted: found only where the game has no such class, and never counted (metavr.os.Build). */
public class AnalyticsEvent {
    public AnalyticsEvent(String name) {}
    public AnalyticsEvent setExtra(String key, Object value) { return this; }
}
