package android.webkit;

/**
 * Guest 侧 android.webkit.ServiceWorkerWebSettings（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ServiceWorkerWebSettings {

    public ServiceWorkerWebSettings() {
    }

    public void setCacheMode(int a0) {
    }

    public int getCacheMode() {
        return 0;
    }

    public void setAllowContentAccess(boolean a0) {
    }

    public boolean getAllowContentAccess() {
        return false;
    }

    public void setAllowFileAccess(boolean a0) {
    }

    public boolean getAllowFileAccess() {
        return false;
    }

    public void setBlockNetworkLoads(boolean a0) {
    }

    public boolean getBlockNetworkLoads() {
        return false;
    }
}
