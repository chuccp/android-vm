package android.webkit;

/**
 * Guest 侧 android.webkit.WebStorage（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebStorage {

    public WebStorage() {
    }

    public void getOrigins(android.webkit.ValueCallback a0) {
    }

    public void getUsageForOrigin(java.lang.String a0, android.webkit.ValueCallback a1) {
    }

    public void getQuotaForOrigin(java.lang.String a0, android.webkit.ValueCallback a1) {
    }

    public void setQuotaForOrigin(java.lang.String a0, long a1) {
    }

    public void deleteOrigin(java.lang.String a0) {
    }

    public void deleteAllData() {
    }

    public static android.webkit.WebStorage getInstance() {
        return null;
    }

    public class Origin {

        public Origin() {
        }

        public java.lang.String getOrigin() {
            return null;
        }

        public long getQuota() {
            return 0L;
        }

        public long getUsage() {
            return 0L;
        }
    }

    public interface QuotaUpdater {

        default void updateQuota(long a0) {
        }
    }
}
