package android.app;

import android.content.Context;
import android.os.Bundle;

/** Native lifecycle invocation seam. */
public final class VmInstrumentation {
    private VmInstrumentation() {
    }

    public static native Application newApplication(Class<?> clazz, Context context);
    public static native void callApplicationOnCreate(Application app);
    public static native void callActivityOnCreate(Activity activity, Bundle bundle);
}
