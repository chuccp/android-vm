package android.graphics;

/**
 * Guest 侧 android.graphics.Picture（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Picture {

    public Picture() {
    }

    public Picture(android.graphics.Picture a0) {
    }

    public void finalize() {
    }

    public android.graphics.Canvas beginRecording(int a0, int a1) {
        return null;
    }

    public void endRecording() {
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public boolean requiresHardwareAcceleration() {
        return false;
    }

    public void draw(android.graphics.Canvas a0) {
    }
}
