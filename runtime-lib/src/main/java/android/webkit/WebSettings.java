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
    private String mUserAgent;
    private int mTextZoom = 100;
    private int mCacheMode = 0;
    private boolean mUseWideViewPort;
    private boolean mLoadWithOverviewMode;
    private boolean mSupportZoom = true;
    private boolean mBuiltInZoomControls;
    private boolean mMediaPlaybackRequiresUserGesture = true;

    public String getUserAgentString() {
        if (mUserAgent == null) mUserAgent = getDefaultUserAgent(null);
        return mUserAgent;
    }

    public void setUserAgentString(String ua) {
        mUserAgent = ua;
    }

    public boolean getLoadsImagesAutomatically() {
        return mLoadsImagesAutomatically;
    }

    public int getTextZoom() {
        return mTextZoom;
    }

    public int getCacheMode() {
        return mCacheMode;
    }

    public void setCacheMode(int mode) {
        mCacheMode = mode;
    }

    public void setDatabaseEnabled(boolean flag) {}
    public boolean getDatabaseEnabled() { return false; }
    public void setDatabasePath(String databasePath) {}
    public void setGeolocationDatabasePath(String databasePath) {}
    public void setAppCacheEnabled(boolean flag) {}
    public void setAppCachePath(String appCachePath) {}
    public void setAppCacheMaxSize(long appCacheMaxSize) {}
    public void setLayoutAlgorithm(LayoutAlgorithm algorithm) {}
    public void setStandardFontFamily(String font) {}
    public void setFixedFontFamily(String font) {}
    public void setSansSerifFontFamily(String font) {}
    public void setSerifFontFamily(String font) {}
    public void setCursiveFontFamily(String font) {}
    public void setFantasyFontFamily(String font) {}
    public void setMinimumFontSize(int size) {}
    public void setMinimumLogicalFontSize(int size) {}
    public void setDefaultFontSize(int size) {}
    public void setDefaultFixedFontSize(int size) {}
    public void setForceUserScalable(boolean flag) {}
    public void setEnableSmoothTransition(boolean enable) {}
    public void setLightTouchEnabled(boolean enabled) {}
    public void setAllowFileAccess(boolean allow) {}
    public void setAllowContentAccess(boolean allow) {}
    public void setAllowFileAccessFromFileURLs(boolean allow) {}
    public void setAllowUniversalAccessFromFileURLs(boolean allow) {}
    public void setJavaScriptCanOpenWindowsAutomatically(boolean flag) {}
    public void setSupportMultipleWindows(boolean support) {}
    public void setDefaultTextEncodingName(String encoding) {}
    public void setPluginState(PluginState state) {}
    public void setRenderPriority(RenderPriority priority) {}
    public void setMediaPlaybackRequiresUserGesture(boolean require) {
        mMediaPlaybackRequiresUserGesture = require;
    }

    public boolean getMediaPlaybackRequiresUserGesture() {
        return mMediaPlaybackRequiresUserGesture;
    }
    public void setMixedContentMode(int mode) {}
    public void setSafeBrowsingEnabled(boolean enabled) {}
    public void setSaveFormData(boolean save) {}
    public boolean getSaveFormData() { return false; }
    public void setGeolocationEnabled(boolean enabled) {}
    public void setDisplayZoomControls(boolean enabled) {}
    public void setOffscreenPreRaster(boolean enabled) {}
    public void setNeedInitialFocus(boolean flag) {}
    public void setBlockNetworkImage(boolean flag) {}
    public void setBlockNetworkLoads(boolean flag) {}
    public void setLoadsImagesAutomatically(boolean flag) {
        mLoadsImagesAutomatically = flag;
    }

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

    public void setUseWideViewPort(boolean use) {
        mUseWideViewPort = use;
    }

    public boolean getUseWideViewPort() {
        return mUseWideViewPort;
    }

    public void setLoadWithOverviewMode(boolean overview) {
        mLoadWithOverviewMode = overview;
    }

    public boolean getLoadWithOverviewMode() {
        return mLoadWithOverviewMode;
    }

    public void setSupportZoom(boolean support) {
        mSupportZoom = support;
    }

    public boolean supportZoom() {
        return mSupportZoom;
    }

    public void setBuiltInZoomControls(boolean enabled) {
        mBuiltInZoomControls = enabled;
    }

    public boolean getBuiltInZoomControls() {
        return mBuiltInZoomControls;
    }

    public void setTextZoom(int textZoom) {
        mTextZoom = textZoom;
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

    public void setSavePassword(boolean save) {
    }
}
