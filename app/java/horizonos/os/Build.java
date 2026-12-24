// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/runtime/java/framework/horizonos/os/Build.java; changed December 2026.
package horizonos.os;

/** An older name of metavr.os.Build. */
public final class Build {
    private Build() {}

    public static final class HorizonOsSdk {
        private HorizonOsSdk() {}
        public static int getVersion() { return metavr.os.Build.Version.getApiVersion(); }
    }

    public static final class Version {
        private Version() {}
        public static int getApiVersion() { return metavr.os.Build.Version.getApiVersion(); }
        public static String getDisplayName() { return metavr.os.Build.Version.getDisplayName(); }
    }
}
