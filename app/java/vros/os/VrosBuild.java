package vros.os;

/** The oldest name of metavr.os.Build. */
public final class VrosBuild {
    private VrosBuild() {}
    public static int getSdkVersion() { return metavr.os.Build.Version.getApiVersion(); }
}
