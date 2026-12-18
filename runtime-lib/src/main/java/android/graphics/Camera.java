package android.graphics;

/**
 * Guest 侧 android.graphics.Camera（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Camera {

    public Camera() {
    }

    public void save() {
    }

    public void restore() {
    }

    public void translate(float a0, float a1, float a2) {
    }

    public void rotateX(float a0) {
    }

    public void rotateY(float a0) {
    }

    public void rotateZ(float a0) {
    }

    public void rotate(float a0, float a1, float a2) {
    }

    public float getLocationX() {
        return 0.0f;
    }

    public float getLocationY() {
        return 0.0f;
    }

    public float getLocationZ() {
        return 0.0f;
    }

    public void setLocation(float a0, float a1, float a2) {
    }

    public void getMatrix(android.graphics.Matrix a0) {
    }

    public void applyToCanvas(android.graphics.Canvas a0) {
    }

    public float dotWithNormal(float a0, float a1, float a2) {
        return 0.0f;
    }

    public void finalize() {
    }
}
