package android.app;

import android.content.Intent;
import android.view.Window;

/** Host/native operations that cannot be expressed by Activity state alone. */
public final class VmActivity {
    private VmActivity() {
    }

    public static native Window getWindow(Activity activity);
    public static native Application getApplication(Activity activity);
    public static native void setContentView(Activity activity, int layoutResId);
    public static native void startActivity(Activity activity, Intent intent);
    public static native String getProcessName();
}
