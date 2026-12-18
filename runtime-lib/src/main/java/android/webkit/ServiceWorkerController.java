package android.webkit;

/**
 * Guest 侧 android.webkit.ServiceWorkerController（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ServiceWorkerController {

    public ServiceWorkerController() {
    }

    public static android.webkit.ServiceWorkerController getInstance() {
        return null;
    }

    public android.webkit.ServiceWorkerWebSettings getServiceWorkerWebSettings() {
        return null;
    }

    public void setServiceWorkerClient(android.webkit.ServiceWorkerClient a0) {
    }
}
