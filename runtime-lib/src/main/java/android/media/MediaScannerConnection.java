package android.media;

/**
 * Guest 侧 android.media.MediaScannerConnection（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaScannerConnection implements android.content.ServiceConnection {

    public MediaScannerConnection() {
    }

    public MediaScannerConnection(android.content.Context a0, android.media.MediaScannerConnection.MediaScannerConnectionClient a1) {
    }

    public void connect() {
    }

    public void disconnect() {
    }

    public boolean isConnected() {
        return false;
    }

    public void scanFile(java.lang.String a0, java.lang.String a1) {
    }

    public static void scanFile(android.content.Context a0, java.lang.String[] a1, java.lang.String[] a2, android.media.MediaScannerConnection.OnScanCompletedListener a3) {
    }

    public void onServiceConnected(android.content.ComponentName a0, android.os.IBinder a1) {
    }

    public void onServiceDisconnected(android.content.ComponentName a0) {
    }

    public interface MediaScannerConnectionClient extends android.media.MediaScannerConnection.OnScanCompletedListener {

        default void onMediaScannerConnected() {
        }
    }

    public interface OnScanCompletedListener {

        default void onScanCompleted(java.lang.String a0, android.net.Uri a1) {
        }
    }
}
