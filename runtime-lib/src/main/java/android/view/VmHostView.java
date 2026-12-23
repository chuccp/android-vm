package android.view;

/**
 * Narrow host seam for host-backed Android View objects.
 *
 * <p>View fields and public semantics stay on the Guest View instance. This
 * class only forwards operations that require a real host View.
 *
 * <p>宿主实现（runtime_contract.cpp 的 HostBridge* 通道）把 guest 类名交给
 * HostUiBridge.createView 建出真实控件，句柄按 guest View 实例登记；场景导出
 * 读到句柄后按宿主视图节点下发，宿主侧不再需要合成句柄。
 */
public final class VmHostView {
    private VmHostView() {
    }

    /** 为这个 guest View 建出对应的宿主真 View（幂等）。 */
    public static native void bind(View view);

    /** guest -> 宿主：把文本推给宿主控件。 */
    public static native void setText(View view, CharSequence text);

    /** 宿主 -> guest：读回宿主控件当前文本。 */
    public static native CharSequence getText(View view);

    /** 释放宿主控件。 */
    public static native void release(View view);

    /** 宿主侧是否已为该 SurfaceTexture 注册 ANativeWindow。 */
    public static native boolean isExternalSurfaceReady(android.graphics.SurfaceTexture texture);
}
