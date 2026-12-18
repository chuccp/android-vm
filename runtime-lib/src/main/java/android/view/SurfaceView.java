package android.view;

/**
 * Guest 侧 android.view.SurfaceView（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SurfaceView extends android.view.View {

    public static final int SURFACE_LIFECYCLE_DEFAULT = 0;
    public static final int SURFACE_LIFECYCLE_FOLLOWS_ATTACHMENT = 2;
    public static final int SURFACE_LIFECYCLE_FOLLOWS_VISIBILITY = 1;

    public SurfaceView(android.content.Context a0) {
        super(a0);
    }

    public SurfaceView(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public SurfaceView(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0);
    }

    public SurfaceView(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0);
    }

    public android.view.SurfaceHolder getHolder() {
        return null;
    }

    public void onAttachedToWindow() {
    }

    public void onWindowVisibilityChanged(int a0) {
    }

    public void setVisibility(int a0) {
    }

    public void setAlpha(float a0) {
    }

    public boolean onSetAlpha(int a0) {
        return false;
    }

    public void onDetachedFromWindow() {
    }

    public void onMeasure(int a0, int a1) {
    }

    public boolean gatherTransparentRegion(android.graphics.Region a0) {
        return false;
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public void dispatchDraw(android.graphics.Canvas a0) {
    }

    public void setClipBounds(android.graphics.Rect a0) {
    }

    public boolean hasOverlappingRendering() {
        return false;
    }

    public void setZOrderMediaOverlay(boolean a0) {
    }

    public void setZOrderOnTop(boolean a0) {
    }

    public void setSecure(boolean a0) {
    }

    public void setSurfaceLifecycle(int a0) {
    }

    public void setDesiredHdrHeadroom(float a0) {
    }

    public android.view.SurfaceControl getSurfaceControl() {
        return null;
    }

    public android.os.IBinder getHostToken() {
        return null;
    }

    public void setChildSurfacePackage(android.view.SurfaceControlViewHost.SurfacePackage a0) {
    }

    public int getImportantForAccessibility() {
        return 0;
    }

    public void onFocusChanged(boolean a0, int a1, android.graphics.Rect a2) {
    }

    public void applyTransactionToFrame(android.view.SurfaceControl.Transaction a0) {
    }
}
