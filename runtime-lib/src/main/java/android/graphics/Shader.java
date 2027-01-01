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
        if (localM == null) {
            mLocalMatrix = null;
        } else {
            // AOSP 语义：Shader 持有局部矩阵的独立副本，调用方后续复用/重置
            // 传入的 Matrix 不应影响已配置的 shader。
            Matrix copy = new Matrix();
            copy.set(localM);
            mLocalMatrix = copy;
        }
    }

    public boolean getLocalMatrix(Matrix localM) {
        if (mLocalMatrix == null) {
            return false;
        }
        localM.set(mLocalMatrix);
        return true;
    }
}
