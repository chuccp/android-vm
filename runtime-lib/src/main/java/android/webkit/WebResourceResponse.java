package android.webkit;

/**
 * Guest 侧 android.webkit.WebResourceResponse（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebResourceResponse {

    public WebResourceResponse() {
    }

    public WebResourceResponse(java.lang.String a0, java.lang.String a1, java.io.InputStream a2) {
    }

    public WebResourceResponse(java.lang.String a0, java.lang.String a1, int a2, java.lang.String a3, java.util.Map a4, java.io.InputStream a5) {
    }

    public void setMimeType(java.lang.String a0) {
    }

    public java.lang.String getMimeType() {
        return null;
    }

    public void setEncoding(java.lang.String a0) {
    }

    public java.lang.String getEncoding() {
        return null;
    }

    public void setStatusCodeAndReasonPhrase(int a0, java.lang.String a1) {
    }

    public int getStatusCode() {
        return 0;
    }

    public java.lang.String getReasonPhrase() {
        return null;
    }

    public void setResponseHeaders(java.util.Map a0) {
    }

    public java.util.Map getResponseHeaders() {
        return null;
    }

    public void setData(java.io.InputStream a0) {
    }

    public java.io.InputStream getData() {
        return null;
    }
}
