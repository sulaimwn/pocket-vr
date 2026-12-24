// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/runtime/java/framework/vros/os/VrosBuild.java; changed December 2026.
package vros.os;

/** The oldest name of metavr.os.Build. */
public final class VrosBuild {
    private VrosBuild() {}
    public static int getSdkVersion() { return metavr.os.Build.Version.getApiVersion(); }
}
