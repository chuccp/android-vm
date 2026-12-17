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

    private Matrix mLocalMatrix;

    public Shader() {
    }

    public void setLocalMatrix(Matrix localM) {
        mLocalMatrix = localM;
    }

    public boolean getLocalMatrix(Matrix localM) {
        if (mLocalMatrix == null) {
            return false;
        }
        localM.set(mLocalMatrix);
        return true;
    }
}
