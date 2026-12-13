package android.webkit;

/** Guest 侧 android.webkit.WebSettings（lib owner，状态面）。 */
public class WebSettings {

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
}
