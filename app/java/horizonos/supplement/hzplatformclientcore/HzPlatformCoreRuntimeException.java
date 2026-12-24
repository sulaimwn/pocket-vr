package horizonos.supplement.hzplatformclientcore;

public class HzPlatformCoreRuntimeException extends RuntimeException {
    private final int code;

    public HzPlatformCoreRuntimeException(int code, String message) {
        super(message);
        this.code = code;
    }
    public int getCode() { return code; }
}
