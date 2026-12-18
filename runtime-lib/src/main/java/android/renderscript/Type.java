package android.renderscript;

/**
 * Guest 侧 android.renderscript.Type（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Type extends android.renderscript.BaseObj {

    public Type() {
    }

    public android.renderscript.Element getElement() {
        return null;
    }

    public int getX() {
        return 0;
    }

    public int getY() {
        return 0;
    }

    public int getZ() {
        return 0;
    }

    public int getYuv() {
        return 0;
    }

    public boolean hasMipmaps() {
        return false;
    }

    public boolean hasFaces() {
        return false;
    }

    public int getCount() {
        return 0;
    }

    public static android.renderscript.Type createX(android.renderscript.RenderScript a0, android.renderscript.Element a1, int a2) {
        return null;
    }

    public static android.renderscript.Type createXY(android.renderscript.RenderScript a0, android.renderscript.Element a1, int a2, int a3) {
        return null;
    }

    public static android.renderscript.Type createXYZ(android.renderscript.RenderScript a0, android.renderscript.Element a1, int a2, int a3, int a4) {
        return null;
    }

    public class Builder {

        public Builder(android.renderscript.RenderScript a0, android.renderscript.Element a1) {
        }

        public android.renderscript.Type.Builder setX(int a0) {
            return null;
        }

        public android.renderscript.Type.Builder setY(int a0) {
            return null;
        }

        public android.renderscript.Type.Builder setZ(int a0) {
            return null;
        }

        public android.renderscript.Type.Builder setMipmaps(boolean a0) {
            return null;
        }

        public android.renderscript.Type.Builder setFaces(boolean a0) {
            return null;
        }

        public android.renderscript.Type.Builder setYuvFormat(int a0) {
            return null;
        }

        public android.renderscript.Type create() {
            return null;
        }
    }

    public enum CubemapFace {

        POSITIVE_X, NEGATIVE_X, POSITIVE_Y, NEGATIVE_Y, POSITIVE_Z, NEGATIVE_Z, POSITVE_X, POSITVE_Y, POSITVE_Z;
    }
}
