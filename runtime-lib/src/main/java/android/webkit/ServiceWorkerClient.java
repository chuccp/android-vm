package android.webkit;

/**
 * Guest 侧 android.webkit.ServiceWorkerClient（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ServiceWorkerClient {

    public ServiceWorkerClient() {
    }

    public android.webkit.WebResourceResponse shouldInterceptRequest(android.webkit.WebResourceRequest a0) {
        return null;
    }
}
