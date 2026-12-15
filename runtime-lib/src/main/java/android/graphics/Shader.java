package android.graphics;

/**
 * Minimal android.graphics.Shader shell. The VM's bitmap path renders through
 * Canvas/Bitmap directly; only the TileMode enum is used by drawables.
 */
public class Shader {

    public enum TileMode {
        CLAMP,
        REPEAT,
        MIRROR
    }

    public Shader() {
    }
}
