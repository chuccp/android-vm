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

    /** AOSP Application.attach(Context)：绑定 base context（ActivityThread/壳反射调用）。 */
    final void attach(Context context) {
        attachBaseContext(context);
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
        synchronized (mActivityLifecycleCallbacks) {
            mActivityLifecycleCallbacks.add(callback);
        }
        android.util.Log.d("NestVmAppLife", "register app=" + this.getClass().getName() + "@" + Integer.toHexString(System.identityHashCode(this)) + " callback=" + callback.getClass().getName()
                + " total=" + mActivityLifecycleCallbacks.size());
    }

    public void unregisterActivityLifecycleCallbacks(ActivityLifecycleCallbacks callback) {
        synchronized (mActivityLifecycleCallbacks) {
            removeByIdentity(mActivityLifecycleCallbacks, callback);
        }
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

    // AOSP Application.dispatchActivity*：Activity 生命周期真值源，逐个回调已注册的
    // ActivityLifecycleCallbacks。先复制数组再遍历，避免回调中增删注册表导致 CME。
    private ActivityLifecycleCallbacks[] collectActivityLifecycleCallbacks() {
        synchronized (mActivityLifecycleCallbacks) {
            if (mActivityLifecycleCallbacks.size() == 0) return null;
            return mActivityLifecycleCallbacks.toArray(new ActivityLifecycleCallbacks[0]);
        }
    }

    public void dispatchActivityPreCreated(Activity activity, android.os.Bundle savedInstanceState) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPreCreated(activity, savedInstanceState);
        }
    }

    public void dispatchActivityCreated(Activity activity, android.os.Bundle savedInstanceState) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        android.util.Log.d("NestVmAppLife", "created app=" + this.getClass().getName() + "@" + Integer.toHexString(System.identityHashCode(this)) + " " + activity.getClass().getName() + " cbs=" + (callbacks == null ? 0 : callbacks.length));
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityCreated(activity, savedInstanceState);
        }
    }

    public void dispatchActivityPostCreated(Activity activity, android.os.Bundle savedInstanceState) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPostCreated(activity, savedInstanceState);
        }
    }

    public void dispatchActivityPreStarted(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPreStarted(activity);
        }
    }

    public void dispatchActivityStarted(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityStarted(activity);
        }
    }

    public void dispatchActivityPostStarted(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPostStarted(activity);
        }
    }

    public void dispatchActivityPreResumed(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPreResumed(activity);
        }
    }

    public void dispatchActivityResumed(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        android.util.Log.d("NestVmAppLife", "resumed app=" + this.getClass().getName() + "@" + Integer.toHexString(System.identityHashCode(this)) + " " + activity.getClass().getName() + " cbs=" + (callbacks == null ? 0 : callbacks.length));
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityResumed(activity);
        }
    }

    public void dispatchActivityPostResumed(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPostResumed(activity);
        }
    }

    public void dispatchActivityPrePaused(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPrePaused(activity);
        }
    }

    public void dispatchActivityPaused(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        android.util.Log.d("NestVmAppLife", "paused " + activity.getClass().getName() + " cbs=" + (callbacks == null ? 0 : callbacks.length));
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPaused(activity);
        }
    }

    public void dispatchActivityPostPaused(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPostPaused(activity);
        }
    }

    public void dispatchActivityPreStopped(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPreStopped(activity);
        }
    }

    public void dispatchActivityStopped(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityStopped(activity);
        }
    }

    public void dispatchActivityPostStopped(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPostStopped(activity);
        }
    }

    public void dispatchActivityPreSaveInstanceState(Activity activity, android.os.Bundle outState) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPreSaveInstanceState(activity, outState);
        }
    }

    public void dispatchActivitySaveInstanceState(Activity activity, android.os.Bundle outState) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivitySaveInstanceState(activity, outState);
        }
    }

    public void dispatchActivityPostSaveInstanceState(Activity activity, android.os.Bundle outState) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPostSaveInstanceState(activity, outState);
        }
    }

    public void dispatchActivityPreDestroyed(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPreDestroyed(activity);
        }
    }

    public void dispatchActivityDestroyed(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        android.util.Log.d("NestVmAppLife", "destroyed " + activity.getClass().getName() + " cbs=" + (callbacks == null ? 0 : callbacks.length));
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityDestroyed(activity);
        }
    }

    public void dispatchActivityPostDestroyed(Activity activity) {
        ActivityLifecycleCallbacks[] callbacks = collectActivityLifecycleCallbacks();
        if (callbacks != null) {
            for (ActivityLifecycleCallbacks cb : callbacks) cb.onActivityPostDestroyed(activity);
        }
    }

    public void onConfigurationChanged(Configuration configuration) {
    }

    public void onLowMemory() {
    }

    public void onTrimMemory(int level) {
    }

    public interface OnProvideAssistDataListener {


        default void onProvideAssistData(android.app.Activity a0, android.os.Bundle a1) {
        }
    }
}
