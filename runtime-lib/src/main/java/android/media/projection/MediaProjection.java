package android.media.projection;

/**
 * Guest 侧 android.media.projection.MediaProjection（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaProjection {

    public MediaProjection() {
    }

    public void registerCallback(android.media.projection.MediaProjection.Callback a0, android.os.Handler a1) {
    }

    public void unregisterCallback(android.media.projection.MediaProjection.Callback a0) {
    }

    public android.hardware.display.VirtualDisplay createVirtualDisplay(java.lang.String a0, int a1, int a2, int a3, int a4, android.view.Surface a5, android.hardware.display.VirtualDisplay.Callback a6, android.os.Handler a7) {
        return null;
    }

    public void stop() {
    }

    public class Callback {

        public Callback() {
        }

        public void onStop() {
        }

        public void onCapturedContentResize(int a0, int a1) {
        }

        public void onCapturedContentVisibilityChanged(boolean a0) {
        }
    }
}
