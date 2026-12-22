package android.webkit;

/**
 * WebView 宿主内核桥接面（VM intrinsic 落点，对齐 AOSP 回调返回通道）。
 */
public final class VmWebViewBridge {

    private VmWebViewBridge() {
    }

    /** action: 1=confirm, 0=cancel；value 仅 prompt 确认时使用。 */
    public static native void dispatchJsResult(int token, int action, String value);
}
