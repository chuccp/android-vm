package android.app;

import android.content.Context;

/**
 * AOSP android.app.Instrumentation 的 guest 面。
 *
 * <p>生命周期链里它只是 {@code Activity.attach(...)} 的一个入参，AOSP 中
 * 承载 "instrumentation 回调" 钩子；VM 目前不需要真回调，故只保留类型与构造。
 * 之前 lib 缺这个类，driver 只能拿到宿主桥接出来的 Instrumentation 实例——那正是
 * "进 VM 后还和宿主有关系" 的一处。
 */
public class Instrumentation {
    public Instrumentation() {
    }

    public Application newApplication(ClassLoader cl, String className, Context context)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        Application app = (Application) cl.loadClass(className).newInstance();
        app.attach(context);
        return app;
    }

    public void callApplicationOnCreate(Application app) {
        app.onCreate();
    }

    public Activity newActivity(ClassLoader cl, String className, android.content.Intent intent)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        return (Activity) cl.loadClass(className).newInstance();
    }

    public void callActivityOnCreate(Activity activity, android.os.Bundle icicle) {
        activity.performCreate(icicle);
    }

    public void callActivityOnPostCreate(Activity activity, android.os.Bundle icicle) {
        activity.onPostCreate(icicle);
    }

    public void callActivityOnNewIntent(Activity activity, android.content.Intent intent) {
        activity.onNewIntent(intent);
    }

    public void callActivityOnDestroy(Activity activity) {
        activity.performDestroy();
    }

    public void callActivityOnRestoreInstanceState(Activity activity, android.os.Bundle savedInstanceState) {
        if (activity != null) {
            activity.onRestoreInstanceState(savedInstanceState);
        }
    }

    public class ActivityMonitor {


        public ActivityMonitor(android.content.IntentFilter a0, android.app.Instrumentation.ActivityResult a1, boolean a2) {
        }

        public ActivityMonitor(java.lang.String a0, android.app.Instrumentation.ActivityResult a1, boolean a2) {
        }

        public ActivityMonitor() {
        }

        public android.content.IntentFilter getFilter() {
            return null;
        }

        public android.app.Instrumentation.ActivityResult getResult() {
            return null;
        }

        public boolean isBlocking() {
            return false;
        }

        public int getHits() {
            return 0;
        }

        public android.app.Activity getLastActivity() {
            return null;
        }

        public android.app.Activity waitForActivity() {
            return null;
        }

        public android.app.Activity waitForActivityWithTimeout(long a0) {
            return null;
        }

        public android.app.Instrumentation.ActivityResult onStartActivity(android.content.Intent a0) {
            return null;
        }
    }

    public final class ActivityResult {


        public ActivityResult(int a0, android.content.Intent a1) {
        }

        public int getResultCode() {
            return 0;
        }

        public android.content.Intent getResultData() {
            return null;
        }
    }
}
