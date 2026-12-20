package android.app;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;

/** Android Activity object state and lifecycle defaults. */
public class Activity extends ContextThemeWrapper {
    Intent mIntent;
    ActivityThread mActivityThread;
    Instrumentation mInstrumentation;
    View mContentView;
    Window mWindow;
    int mThemeResId;
    private CharSequence mTitle = "";
    private int mRequestedOrientation = -1;
    private boolean mFinished;
    int mLaunchedRequestCode = -1;
    int mResultCode = 0;
    Intent mResultData;

    public Activity() {
        super();
    }

    public void attach(Context base, ActivityThread activityThread,
                       Instrumentation instrumentation, Intent intent) {
        attachBaseContext(base);
        mActivityThread = activityThread;
        mInstrumentation = instrumentation;
        mIntent = intent;
    }

    // AOSP Activity.perform*：由框架生命周期驱动调用，内部按
    // Pre → onXxx → dispatchXxx → Post 顺序派发 Application.ActivityLifecycleCallbacks。
    // 应用层（含工具库的「当前前台 Activity / Activity 栈」注册表）依赖这些回调。
    protected void performCreate(Bundle savedInstanceState) {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreCreated(this, savedInstanceState);
        onCreate(savedInstanceState);
        if (app != null) app.dispatchActivityCreated(this, savedInstanceState);
        if (app != null) app.dispatchActivityPostCreated(this, savedInstanceState);
    }

    protected void performStart() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreStarted(this);
        onStart();
        if (app != null) app.dispatchActivityStarted(this);
        if (app != null) app.dispatchActivityPostStarted(this);
    }

    protected void performRestart() {
        onRestart();
    }

    protected void performResume() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreResumed(this);
        onResume();
        if (app != null) app.dispatchActivityResumed(this);
        if (app != null) app.dispatchActivityPostResumed(this);
    }

    protected void performPause() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPrePaused(this);
        onPause();
        if (app != null) app.dispatchActivityPaused(this);
        if (app != null) app.dispatchActivityPostPaused(this);
    }

    protected void performStop() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreStopped(this);
        onStop();
        if (app != null) app.dispatchActivityStopped(this);
        if (app != null) app.dispatchActivityPostStopped(this);
    }

    protected void performDestroy() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreDestroyed(this);
        onDestroy();
        if (app != null) app.dispatchActivityDestroyed(this);
        if (app != null) app.dispatchActivityPostDestroyed(this);
    }

    protected void performSaveInstanceState(Bundle outState) {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreSaveInstanceState(this, outState);
        onSaveInstanceState(outState);
        if (app != null) app.dispatchActivitySaveInstanceState(this, outState);
        if (app != null) app.dispatchActivityPostSaveInstanceState(this, outState);
    }

    protected void onSaveInstanceState(Bundle outState) {
    }

    protected void onCreate(Bundle savedInstanceState) {
    }

    protected void onStart() {
    }

    protected void onPostCreate(Bundle savedInstanceState) {
    }

    protected void onResume() {
    }

    protected void onPostResume() {
    }

    protected void onPause() {
    }

    protected void onStop() {
    }

    protected void onRestart() {
    }

    protected void onDestroy() {
    }

    public void runOnUiThread(Runnable action) {
        if (action == null) throw new NullPointerException("action == null");
        Looper main = Looper.getMainLooper();
        if (Thread.currentThread() == main.getThread()) {
            action.run();
        } else {
            new Handler(main).post(action);
        }
    }

    public LayoutInflater getLayoutInflater() {
        return LayoutInflater.from(this);
    }

    public void setContentView(View view) {
        // AOSP：Activity.setContentView(View) 委派给 Window（PhoneWindow 会
        // installDecor 并把内容挂入 android.R.id.content 父容器）。
        getWindow().setContentView(view);
    }

    public void setContentView(View view, ViewGroup.LayoutParams params) {
        getWindow().setContentView(view, params);
    }

    public void setContentView(int layoutResId) {
        VmHostActivity.setContentView(this, layoutResId);
    }

    public void addContentView(View view, ViewGroup.LayoutParams params) {
        VmHostActivity.addContentView(this, view, params);
    }

    public View findViewById(int id) {
        Window window = getWindow();
        if (window != null) {
            View found = window.findViewById(id);
            if (found != null) return found;
        }
        return findById(mContentView, id);
    }

    private static View findById(View root, int id) {
        if (root == null) return null;
        if (root.getId() == id) return root;
        if (!(root instanceof ViewGroup)) return null;
        ViewGroup group = (ViewGroup) root;
        for (int i = 0; i < group.getChildCount(); i++) {
            View found = findById(group.getChildAt(i), id);
            if (found != null) return found;
        }
        return null;
    }

    public Window getWindow() {
        Window window = VmHostActivity.getWindow(this);
        mWindow = window;
        return window;
    }

    private android.window.OnBackInvokedDispatcher mBackInvokedDispatcher;

    /** AOSP API 33+：Activity.getOnBackInvokedDispatcher 恒非空（委托窗口预测返回分发器）。 */
    public android.window.OnBackInvokedDispatcher getOnBackInvokedDispatcher() {
        if (mBackInvokedDispatcher == null) {
            mBackInvokedDispatcher = new android.window.WindowOnBackInvokedDispatcher();
        }
        return mBackInvokedDispatcher;
    }

    public View getCurrentFocus() {
        if (mContentView != null) {
            View focused = mContentView.findFocus();
            if (focused != null) return focused;
        }
        Window window = mWindow != null ? mWindow : getWindow();
        if (window == null) return null;
        View decor = window.peekDecorView();
        return decor != null ? decor.findFocus() : null;
    }

    public Intent getIntent() {
        return mIntent;
    }

    public void setIntent(Intent intent) {
        mIntent = intent;
    }

    public Application getApplication() {
        return VmHostActivity.getApplication(this);
    }

    public ComponentName getComponentName() {
        return new ComponentName(this, getClass());
    }

    public String getLocalClassName() {
        String packageName = getPackageName();
        String className = getClass().getName();
        if (packageName != null && className.startsWith(packageName + ".")) {
            return className.substring(packageName.length() + 1);
        }
        return className;
    }

    public FragmentManager getFragmentManager() {
        return VmFragment.managerFor(this);
    }

    public void setTitle(CharSequence title) {
        mTitle = title;
    }

    public final CharSequence getTitle() {
        return mTitle;
    }

    public void startActivity(Intent intent) {
        VmHostActivity.startActivity(this, intent);
    }

    public void startActivity(Intent intent, Bundle options) {
        startActivity(intent);
    }

    public void startActivityForResult(Intent intent, int requestCode) {
        VmHostActivity.startActivityForResult(this, intent, requestCode);
    }

    public void startActivityForResult(Intent intent, int requestCode, Bundle options) {
        VmHostActivity.startActivityForResult(this, intent, requestCode);
    }

    public void registerActivityLifecycleCallbacks(
            Application.ActivityLifecycleCallbacks callback) {
        Application application = getApplication();
        if (application != null) application.registerActivityLifecycleCallbacks(callback);
    }

    public void unregisterActivityLifecycleCallbacks(
            Application.ActivityLifecycleCallbacks callback) {
        Application application = getApplication();
        if (application != null) application.unregisterActivityLifecycleCallbacks(callback);
    }

    public final boolean isTaskRoot() {
        return true;
    }

    public final int getTaskId() {
        return 1;
    }

    public boolean isDestroyed() {
        return false;
    }

    public boolean isFinishing() {
        return mFinished;
    }

    public Object getLastNonConfigurationInstance() {
        return null;
    }

    public Object onRetainNonConfigurationInstance() {
        return null;
    }

    public Object getLastCustomNonConfigurationInstance() {
        return null;
    }

    public void finish() {
        mFinished = true;
        VmHostActivity.finish(this);
    }

    public void finishAffinity() {
    }

    public void finishAndRemoveTask() {
    }

    public void overridePendingTransition(int enterAnim, int exitAnim) {
    }

    public void setRequestedOrientation(int requestedOrientation) {
        if (requestedOrientation < -1 || requestedOrientation > 15) {
            throw new IllegalArgumentException(
                    "Invalid requested orientation: " + requestedOrientation);
        }
        mRequestedOrientation = requestedOrientation;
    }

    public int getRequestedOrientation() {
        return mRequestedOrientation;
    }

    public void setResult(int resultCode) {
        mResultCode = resultCode;
        mResultData = null;
    }

    public void setResult(int resultCode, Intent data) {
        mResultCode = resultCode;
        mResultData = data;
    }

    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
    }

    public Activity getParent() {
        return null;
    }

    public Intent getParentActivityIntent() {
        return null;
    }

    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event == null) return false;
        // AOSP Activity.dispatchKeyEvent 会先经 Window 向内容视图派发，未处理
        // 时由 OnBackInvoked/onKeyUp 触发返回。宿主目前已把未处理的按键转发
        // 给焦点 View；这里补齐 Activity 自身对 BACK 的默认兜底，保证没有
        // 焦点 View/未注册 key listener 的页面（如空白容器 Activity）也能返回。
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                onKeyDown(KeyEvent.KEYCODE_BACK, event);
                return true;
            }
            if (event.getAction() == KeyEvent.ACTION_UP) {
                return onKeyUp(KeyEvent.KEYCODE_BACK, event);
            }
        }
        return false;
    }

    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BACK) {
            // 与 AOSP Activity.onKeyDown 一致：BACK 按下消费，抬起时触发返回。
            return true;
        }
        return false;
    }

    public boolean onKeyUp(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BACK) {
            if (!mFinished) onBackPressed();
            return true;
        }
        return false;
    }

    public void onBackPressed() {
        if (!mFinished) finish();
    }
}
