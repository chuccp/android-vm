package android.app;

import android.content.Context;
import android.os.Bundle;

/** Application/activity lifecycle entry points used by the host driver. */
public class Instrumentation {
    public Instrumentation() {
    }

    public static Application newApplication(Class<?> clazz, Context context) {
        return VmInstrumentation.newApplication(clazz, context);
    }

    public void callApplicationOnCreate(Application app) {
        VmInstrumentation.callApplicationOnCreate(app);
    }

    public void callActivityOnCreate(Activity activity, Bundle bundle) {
        VmInstrumentation.callActivityOnCreate(activity, bundle);
    }

    public void callActivityOnResume(Activity activity) {
    }
}
