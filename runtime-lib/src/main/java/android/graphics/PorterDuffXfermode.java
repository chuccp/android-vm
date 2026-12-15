package android.graphics;

/**
 * Minimal AOSP PorterDuffXfermode. The VM exposes the type so image
 * transformation utilities can initialize; blend-mode rendering is handled by
 * the guest Canvas/Paint path where supported.
 */
public class PorterDuffXfermode extends Xfermode {

    private final PorterDuff.Mode mode;

    public PorterDuffXfermode(PorterDuff.Mode mode) {
        this.mode = mode;
    }

    public PorterDuff.Mode getMode() {
        return mode;
    }
}
