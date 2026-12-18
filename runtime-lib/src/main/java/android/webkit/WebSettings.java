package android.webkit;

/** Guest 侧 android.webkit.WebSettings（lib owner，状态面）。 */
public class WebSettings {

    /** 与 Android WebSettings.getDefaultUserAgent(Context) 同语义：返回 WebView 默认 UA。 */
    public static String getDefaultUserAgent(android.content.Context context) {
        String release = android.os.Build.VERSION.RELEASE;
        if (release == null) release = "14";
        String model = android.os.Build.MODEL;
        if (model == null) model = "Android";
        String id = android.os.Build.ID;
        if (id == null) id = "UP1A";
        return "Mozilla/5.0 (Linux; Android " + release + "; " + model
            + " Build/" + id + ") AppleWebKit/537.36 (KHTML, like Gecko) "
            + "Version/4.0 Chrome/120.0.0.0 Mobile Safari/537.36";
    }

    private boolean mJavaScriptEnabled;
    private boolean mDomStorageEnabled;
    private boolean mLoadsImagesAutomatically = true;

    public void setJavaScriptEnabled(boolean flag) {
        mJavaScriptEnabled = flag;
    }

    public boolean getJavaScriptEnabled() {
        return mJavaScriptEnabled;
    }

    public void setDomStorageEnabled(boolean flag) {
        mDomStorageEnabled = flag;
    }

    public boolean getDomStorageEnabled() {
        return mDomStorageEnabled;
    }

    public void setLoadsImagesAutomatically(boolean flag) {
        mLoadsImagesAutomatically = flag;
    }

    public void setUseWideViewPort(boolean use) {
    }

    public void setLoadWithOverviewMode(boolean overview) {
    }

    public void setSupportZoom(boolean support) {
    }

    public void setBuiltInZoomControls(boolean enabled) {
    }

    public void setCacheMode(int mode) {
    }

    public void setTextZoom(int textZoom) {
    }

    public enum LayoutAlgorithm {


        NORMAL, SINGLE_COLUMN, NARROW_COLUMNS, TEXT_AUTOSIZING;
    }

    public enum PluginState {


        ON, ON_DEMAND, OFF;
    }

    public enum RenderPriority {


        NORMAL, HIGH, LOW;
    }

    public enum TextSize {


        SMALLEST, SMALLER, NORMAL, LARGER, LARGEST;
    }

    public enum ZoomDensity {


        FAR, MEDIUM, CLOSE;
    }
}
