package android.app;

import java.util.ArrayList;

/** Main process bookkeeping object populated by the lifecycle driver. */
public final class ActivityThread {
    Application mInitialApplication;
    ArrayList<Application> mAllApplications;
    Instrumentation mInstrumentation;
    private static ActivityThread sCurrentActivityThread;

    public ActivityThread() {
        mAllApplications = new ArrayList<>();
    }

    public static ActivityThread currentActivityThread() {
        return sCurrentActivityThread;
    }

    public static Application currentApplication() {
        ActivityThread thread = sCurrentActivityThread;
        return thread != null ? thread.mInitialApplication : null;
    }

    public static String currentPackageName() {
        Application application = currentApplication();
        return application != null ? application.getPackageName() : null;
    }

    public static String currentOpPackageName() {
        return currentPackageName();
    }

    public static String currentProcessName() {
        String packageName = currentPackageName();
        return packageName != null ? packageName : "";
    }

    public String getProcessName() {
        return currentProcessName();
    }

    /** AOSP ActivityThread#getApplication(): current process Application instance. */
    public Application getApplication() {
        return mInitialApplication != null ? mInitialApplication : currentApplication();
    }

    public Instrumentation getInstrumentation() {
        return mInstrumentation;
    }

    public Object getApplicationThread() {
        return null;
    }
}
