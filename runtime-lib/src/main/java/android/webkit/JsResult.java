package android.webkit;

/**
 * Guest 侧 android.webkit.JsResult（AOSP 公开面）。
 *
 * <p>JS 对话框结果经宿主 WebView 对话框回调通道回传；token=0 表示独立创建
 * 的桩实例（无宿主对话框可确认时保持 no-op）。
 */
public class JsResult {

    private final int mHostToken;

    public JsResult() {
        mHostToken = 0;
    }

    JsResult(int hostToken) {
        mHostToken = hostToken;
    }

    protected void dispatchHostResult(int action, String value) {
        if (mHostToken != 0) {
            VmWebViewBridge.dispatchJsResult(mHostToken, action, value);
        }
    }

    public void cancel() {
        dispatchHostResult(0, null);
    }

    public void confirm() {
        dispatchHostResult(1, null);
    }
}
