package android.webkit;

/** Guest 侧 android.webkit.JsPromptResult（AOSP 公开面）。 */
public class JsPromptResult extends android.webkit.JsResult {

    public JsPromptResult() {
        super();
    }

    JsPromptResult(int hostToken) {
        super(hostToken);
    }

    public void confirm(java.lang.String result) {
        dispatchHostResult(1, result);
    }
}
