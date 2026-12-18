package android.webkit;

/**
 * Guest 侧 android.webkit.TracingConfig（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TracingConfig {

    public static final int CATEGORIES_ALL = 1;
    public static final int CATEGORIES_ANDROID_WEBVIEW = 2;
    public static final int CATEGORIES_FRAME_VIEWER = 64;
    public static final int CATEGORIES_INPUT_LATENCY = 8;
    public static final int CATEGORIES_JAVASCRIPT_AND_RENDERING = 32;
    public static final int CATEGORIES_NONE = 0;
    public static final int CATEGORIES_RENDERING = 16;
    public static final int CATEGORIES_WEB_DEVELOPER = 4;
    public static final int RECORD_CONTINUOUSLY = 1;
    public static final int RECORD_UNTIL_FULL = 0;

    public TracingConfig() {
    }

    public int getPredefinedCategories() {
        return 0;
    }

    public java.util.List getCustomIncludedCategories() {
        return null;
    }

    public int getTracingMode() {
        return 0;
    }

    public class Builder {

        public Builder() {
        }

        public android.webkit.TracingConfig build() {
            return null;
        }

        public android.webkit.TracingConfig.Builder addCategories(int[] a0) {
            return null;
        }

        public android.webkit.TracingConfig.Builder addCategories(java.lang.String[] a0) {
            return null;
        }

        public android.webkit.TracingConfig.Builder addCategories(java.util.Collection a0) {
            return null;
        }

        public android.webkit.TracingConfig.Builder setTracingMode(int a0) {
            return null;
        }
    }
}
