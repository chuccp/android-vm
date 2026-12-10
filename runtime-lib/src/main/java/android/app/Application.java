package android.app;

import android.content.ComponentCallbacks;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;

import java.util.ArrayList;

/** Process-level application object and callback registries. */
public class Application extends ContextWrapper {
    public interface ActivityLifecycleCallbacks {
        default void onActivityPreCreated(Activity activity, android.os.Bundle bundle) {
        }

        void onActivityCreated(Activity activity, android.os.Bundle bundle);

        default void onActivityPostCreated(Activity activity, android.os.Bundle bundle) {
        }

        default void onActivityPreStarted(Activity activity) {
        }

        void onActivityStarted(Activity activity);

        default void onActivityPostStarted(Activity activity) {
        }

        default void onActivityPreResumed(Activity activity) {
        }

        void onActivityResumed(Activity activity);

        default void onActivityPostResumed(Activity activity) {
        }

        default void onActivityPrePaused(Activity activity) {
        }

        void onActivityPaused(Activity activity);

        default void onActivityPostPaused(Activity activity) {
        }

        default void onActivityPreStopped(Activity activity) {
        }

        void onActivityStopped(Activity activity);

        default void onActivityPostStopped(Activity activity) {
        }

        void onActivitySaveInstanceState(Activity activity, android.os.Bundle bundle);

        default void onActivityPreSaveInstanceState(Activity activity,
                                                    android.os.Bundle bundle) {
        }

        default void onActivityPostSaveInstanceState(Activity activity,
                                                     android.os.Bundle bundle) {
        }

        default void onActivityPreDestroyed(Activity activity) {
        }

        void onActivityDestroyed(Activity activity);

        default void onActivityPostDestroyed(Activity activity) {
        }
    }

    private final ArrayList<ActivityLifecycleCallbacks> mActivityLifecycleCallbacks =
            new ArrayList<>();
    private final ArrayList<ComponentCallbacks> mComponentCallbacks = new ArrayList<>();

    public Application() {
        super(null);
    }

    public void onCreate() {
    }

    public void onTerminate() {
    }

    public static String getProcessName() {
        return VmHostActivity.getProcessName();
    }

    public void registerActivityLifecycleCallbacks(ActivityLifecycleCallbacks callback) {
        if (callback == null) throw new NullPointerException("callback == null");
        mActivityLifecycleCallbacks.add(callback);
    }

    public void unregisterActivityLifecycleCallbacks(ActivityLifecycleCallbacks callback) {
        removeByIdentity(mActivityLifecycleCallbacks, callback);
    }

    public void registerComponentCallbacks(ComponentCallbacks callbacks) {
        if (callbacks == null) throw new NullPointerException("callbacks == null");
        mComponentCallbacks.add(callbacks);
    }

    public void unregisterComponentCallbacks(ComponentCallbacks callbacks) {
        removeByIdentity(mComponentCallbacks, callbacks);
    }

    private static void removeByIdentity(ArrayList<?> list, Object value) {
        for (int i = 0; i < list.size(); i++) {
            if (list.get(i) == value) {
                list.remove(i);
                return;
            }
        }
    }

    public void onConfigurationChanged(Configuration configuration) {
    }

    public void onLowMemory() {
    }

    public void onTrimMemory(int level) {
    }
}
