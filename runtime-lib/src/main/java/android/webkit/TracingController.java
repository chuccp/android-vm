package android.webkit;

/**
 * Guest 侧 android.webkit.TracingController（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TracingController {

    public TracingController() {
    }

    public static android.webkit.TracingController getInstance() {
        return null;
    }

    public void start(android.webkit.TracingConfig a0) {
    }

    public boolean stop(java.io.OutputStream a0, java.util.concurrent.Executor a1) {
        return false;
    }

    public boolean isTracing() {
        return false;
    }
}
