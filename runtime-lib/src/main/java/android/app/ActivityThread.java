package android.app;

import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.ProviderInfo;
import android.app.servertransaction.ClientTransaction;
import android.app.servertransaction.LaunchActivityItem;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.MessageQueue;

import java.util.ArrayList;
import java.util.List;

/** Main process bookkeeping object populated by the lifecycle driver. */
public final class ActivityThread {
    Application mInitialApplication;
    ArrayList<Application> mAllApplications;
    /** AOSP 进程绑定信息：加固壳/运行库经 JNI 读取 mBoundApplication 的 info/appInfo。 */
    public AppBindData mBoundApplication;
    Instrumentation mInstrumentation;
    /**
     * AOSP ActivityThread.mH：主线程 Handler。部分框架/安全组件会通过反射替换
     * Handler.mCallback 来拦截 LAUNCH_ACTIVITY 等框架消息并注入启动期初始化，
     * 因此这里保留与 AOSP 同名的 Handler 字段，并由启动链路投递对应消息。
     */
    public Handler mH;
    /** 待 ActivityThread 处理的 LAUNCH_ACTIVITY 消息（AOSP 进程启动主队列语义）。 */
    public Message mPendingLaunchMessage;
    /** 本次 attach 是否已由待处理 LAUNCH_ACTIVITY 消息覆盖（避免重复派发）。 */
    private boolean mPendingLaunchDispatchedForAttach;
    private static ActivityThread sCurrentActivityThread;

    /** AOSP ActivityThread$AppBindData 的最小字段面（壳与框架绑定面）。 */
    public static class AppBindData {
        public LoadedApk info;
        public ApplicationInfo appInfo;
        public String processName;
        public Instrumentation instrumentation;
        public List<ProviderInfo> providers;
        public int uid;
        public int targetSdkVersion;
        public boolean restrictedBackupMode;
        public boolean persistent;

        public AppBindData() {
        }
    }

    public ActivityThread() {
        mAllApplications = new ArrayList<>();
        mH = new H();
    }

    /** AOSP ActivityThread.H 的最小骨架：生命周期仍由 VM 生命周期驱动承载。 */
    public static final class H extends Handler {
        public H() {
            super(Looper.getMainLooper());
        }

        @Override
        public void handleMessage(Message msg) {
            // 框架侧 lifecycle_driver 已负责真正的 Activity 生命周期。
        }
    }

    /** AOSP LAUNCH_ACTIVITY_P_OR_ABOVE 消息号（SDK>=28）。 */
    public static final int LAUNCH_ACTIVITY = 159;

    /**
     * 等价 AOSP ActivityThread.H 在 activity 创建前处理 LAUNCH_ACTIVITY：
     * 同步走一遍 mH.dispatchMessage，使已安装的 Handler.Callback（含应用
     * 通过反射挂载的桥接层）能在 onCreate 之前完成启动期初始化。
     */
    public static void dispatchFrameworkLaunchMessage(Object activity) {
        ActivityThread thread = sCurrentActivityThread;
        if (thread == null || thread.mH == null) return;
        if (thread.mPendingLaunchDispatchedForAttach) {
            thread.mPendingLaunchDispatchedForAttach = false;
            return;
        }
        Message msg = Message.obtain(thread.mH, LAUNCH_ACTIVITY, activity);
        thread.mH.dispatchMessage(msg);
    }

    /**
     * AOSP ActivityThread 冷启动语义：主线程 MessageQueue 中挂有服务端下发的
     * LAUNCH_ACTIVITY 事务消息（what=159，obj=ClientTransaction，含
     * LaunchActivityItem），在 Application 绑定/初始化期间可被应用读取，
     * 直到 ActivityThread 处理它真正启动 Activity。
     *
     * <p>VM 生命周期由 lifecycle_driver 直接驱动，因此用隐式语义等价：消息先
     * 以未来 when 入主队列（不阻塞实时消息泵），到启动 Activity 前由
     * {@link #dispatchPendingLaunch()} 摘出并交给 mH 处理。
     */
    public void installPendingLaunch(Intent intent, ActivityInfo info, String referrer) {
        if (mH == null || intent == null) return;
        ClientTransaction tx = new ClientTransaction();
        LaunchActivityItem item = new LaunchActivityItem();
        item.setIntent(intent);
        item.setInfo(info);
        item.setReferrer(referrer);
        item.setState(new Object());
        tx.addCallback(item);
        Message message = Message.obtain(mH);
        message.what = LAUNCH_ACTIVITY;
        message.obj = tx;
        mPendingLaunchMessage = message;
        long when = android.os.SystemClock.uptimeMillis() + 3600000L;
        mH.sendMessageAtTime(message, when);
        debugMainQueue("installPendingLaunch when=" + when + " obj=" + message.obj);
    }

    /** 临时诊断：打印主 Looper 队列链。 */
    public void debugMainQueue(String tag) {
        if (mH == null) return;
        MessageQueue queue = mH.getLooper().getQueue();
        StringBuilder sb = new StringBuilder(tag).append(" head=");
        Message cur = queue.peekForDebug();
        int guard = 0;
        while (cur != null && guard < 8) {
            sb.append("{what=").append(cur.what)
              .append(",when=").append(cur.getWhen())
              .append(",obj=").append(cur.obj == null ? "null" : cur.obj.getClass().getName())
              .append(":").append(cur.obj).append("}");
            cur = cur.nextForDebug();
            guard++;
            if (cur != null) sb.append("->");
        }
    }

    /** ActivityThread 处理待定 LAUNCH_ACTIVITY 消息（摘出队列并派发给 mH）。 */
    public boolean dispatchPendingLaunch() {
        Message message = mPendingLaunchMessage;
        if (message == null || mH == null) return false;
        mPendingLaunchMessage = null;
        MessageQueue queue = mH.getLooper().getQueue();
        debugMainQueue("dispatchPendingLaunch obj=" + message.obj);
        queue.removeForDispatch(message);
        mPendingLaunchDispatchedForAttach = true;
        mH.dispatchMessage(message);
        queue.recycleDispatched(message);
        return true;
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
