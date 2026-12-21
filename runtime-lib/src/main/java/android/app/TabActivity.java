package android.app;

import android.os.Bundle;
import android.widget.TabHost;

/** AOSP android.app.TabActivity（TabHost 容器基类公开面补齐）。 */
public class TabActivity extends ActivityGroup {
    private TabHost mTabHost;

    public TabActivity() {
    }

    public TabHost getTabHost() {
        return mTabHost;
    }

    public void setDefaultTab(String tag) {
    }

    public void setDefaultTab(int index) {
    }

    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
    }
}
