package android.webkit;

/** Guest 侧 android.webkit.WebChromeClient（lib owner，最小面）。 */
public class WebChromeClient {

    public void onProgressChanged(WebView view, int newProgress) {
    }

    public void onReceivedTitle(WebView view, String title) {
    }

    public interface CustomViewCallback {


        default void onCustomViewHidden() {
        }
    }

    public class FileChooserParams {

        public static final int MODE_OPEN = 0;
        public static final int MODE_OPEN_MULTIPLE = 1;
        public static final int MODE_SAVE = 3;

        public FileChooserParams() {
        }

        public static android.net.Uri[] parseResult(int a0, android.content.Intent a1) {
            return null;
        }

        public int getMode() {
            return 0;
        }

        public java.lang.String[] getAcceptTypes() {
            return null;
        }

        public boolean isCaptureEnabled() {
            return false;
        }

        public java.lang.CharSequence getTitle() {
            return null;
        }

        public java.lang.String getFilenameHint() {
            return null;
        }

        public android.content.Intent createIntent() {
            return null;
        }
    }
}
