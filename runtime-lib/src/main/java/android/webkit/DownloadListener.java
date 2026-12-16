package android.webkit;

/** Guest side android.webkit.DownloadListener interface. */
public interface DownloadListener {
    void onDownloadStart(String url, String userAgent, String contentDisposition,
                         String mimetype, long contentLength);
}
