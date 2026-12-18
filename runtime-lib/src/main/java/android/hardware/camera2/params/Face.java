package android.hardware.camera2.params;

/**
 * Guest 侧 android.hardware.camera2.params.Face（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Face {

    public static final int ID_UNSUPPORTED = -1;
    public static final int SCORE_MAX = 100;
    public static final int SCORE_MIN = 1;

    public Face() {
    }

    public android.graphics.Rect getBounds() {
        return null;
    }

    public int getScore() {
        return 0;
    }

    public int getId() {
        return 0;
    }

    public android.graphics.Point getLeftEyePosition() {
        return null;
    }

    public android.graphics.Point getRightEyePosition() {
        return null;
    }

    public android.graphics.Point getMouthPosition() {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(android.hardware.camera2.params.Face a0) {
        }

        public android.hardware.camera2.params.Face.Builder setBounds(android.graphics.Rect a0) {
            return null;
        }

        public android.hardware.camera2.params.Face.Builder setScore(int a0) {
            return null;
        }

        public android.hardware.camera2.params.Face.Builder setId(int a0) {
            return null;
        }

        public android.hardware.camera2.params.Face.Builder setLeftEyePosition(android.graphics.Point a0) {
            return null;
        }

        public android.hardware.camera2.params.Face.Builder setRightEyePosition(android.graphics.Point a0) {
            return null;
        }

        public android.hardware.camera2.params.Face.Builder setMouthPosition(android.graphics.Point a0) {
            return null;
        }

        public android.hardware.camera2.params.Face build() {
            return null;
        }
    }
}
