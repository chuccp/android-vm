package android.app;

/**
 * Guest 侧 android.app.SharedElementCallback（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SharedElementCallback {

    public SharedElementCallback() {
    }

    public void onSharedElementStart(java.util.List a0, java.util.List a1, java.util.List a2) {
    }

    public void onSharedElementEnd(java.util.List a0, java.util.List a1, java.util.List a2) {
    }

    public void onRejectSharedElements(java.util.List a0) {
    }

    public void onMapSharedElements(java.util.List a0, java.util.Map a1) {
    }

    public android.os.Parcelable onCaptureSharedElementSnapshot(android.view.View a0, android.graphics.Matrix a1, android.graphics.RectF a2) {
        return null;
    }

    public android.view.View onCreateSnapshotView(android.content.Context a0, android.os.Parcelable a1) {
        return null;
    }

    public void onSharedElementsArrived(java.util.List a0, java.util.List a1, android.app.SharedElementCallback.OnSharedElementsReadyListener a2) {
    }

    public interface OnSharedElementsReadyListener {

        default void onSharedElementsReady() {
        }
    }
}
