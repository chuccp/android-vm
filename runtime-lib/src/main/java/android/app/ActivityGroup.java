package android.app;

import android.os.Bundle;

/** AOSP android.app.ActivityGroup（多 Activity 容器基类公开面补齐）。 */
public class ActivityGroup extends Activity {
    public static final String PARENT_ACTIVITY = "android.intent.extra.PARENT_ACTIVITY";

    public ActivityGroup() {
    }

    public Activity getCurrentActivity() {
        return null;
    }

    public String getLocalActivityManager() {
        return null;
    }

    public void onResume() {
        super.onResume();
    }

    public void onPause() {
        super.onPause();
    }
}
