package android.app;

import android.content.Intent;
import android.view.View;
import android.view.Window;

/** Narrow host seam for Activity operations that need the real host window. */
public final class VmHostActivity {
    private VmHostActivity() {
    }

    public static native Window getWindow(Activity activity);

    public static native Application getApplication(Activity activity);

    public static native void setContentView(Activity activity, View content);

    public static native void setContentView(Activity activity, int layoutResId);

    public static native void addContentView(Activity activity, View view,
                                             android.view.ViewGroup.LayoutParams params);

    public static native void startActivity(Activity activity, Intent intent);

    public static native void startActivityForResult(Activity activity, Intent intent,
                                                     int requestCode);

    public static native void finish(Activity activity);

    public static native String getProcessName();
}
