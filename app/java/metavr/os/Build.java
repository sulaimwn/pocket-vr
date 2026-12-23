package metavr.os;

/**
 * The headset's system has classes that Android does not, and games ask them how new it is:
 * without an answer, some want an update of the headset. These have the same names and are
 * found only where a game has none of its own. The names changed twice: vros.os, horizonos.os.
 */
public final class Build {
    static final int SYSTEM = 207;  // of December 2026

    private Build() {}

    public static final class Version {
        private Version() {}
        public static int getApiVersion() { return SYSTEM; }
        public static String getDisplayName() { return "v" + SYSTEM; }
    }
}
