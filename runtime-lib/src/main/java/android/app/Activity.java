package android.app;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.view.Menu;
import android.view.MenuItem;
import android.view.ActionMode;
import android.view.MotionEvent;
import android.view.accessibility.AccessibilityEvent;

/** Android Activity object state and lifecycle defaults. */
public class Activity extends ContextThemeWrapper implements Window.Callback {
    Intent mIntent;
    Application mApplication;
    ActivityThread mActivityThread;
    Instrumentation mInstrumentation;
    public View mContentView;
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
        mApplication = activityThread != null ? activityThread.mInitialApplication : null;
        mIntent = intent;
        // AOSP：Activity 创建前由 ActivityThread.H 处理 LAUNCH_ACTIVITY（H 的
        // mCallback 可能被应用桥接替换）；VM 直接驱动生命周期时补上这一消息面。
        ActivityThread.dispatchFrameworkLaunchMessage(this);
    }

    // AOSP Activity.perform*：由框架生命周期驱动调用，内部按
    // Pre → onXxx → dispatchXxx → Post 顺序派发 Application.ActivityLifecycleCallbacks。
    // 应用层（含工具库的「当前前台 Activity / Activity 栈」注册表）依赖这些回调。
    protected void performCreate(Bundle savedInstanceState) {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreCreated(this, savedInstanceState);
        onCreate(savedInstanceState);
        getFragmentManager().dispatchActivityCreated();
        if (app != null) app.dispatchActivityCreated(this, savedInstanceState);
        if (app != null) app.dispatchActivityPostCreated(this, savedInstanceState);
    }

    protected void performStart() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreStarted(this);
        onStart();
        getFragmentManager().dispatchStart();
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
        getFragmentManager().dispatchResume();
        if (app != null) app.dispatchActivityResumed(this);
        if (app != null) app.dispatchActivityPostResumed(this);
    }

    protected void performPause() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPrePaused(this);
        getFragmentManager().dispatchPause();
        onPause();
        if (app != null) app.dispatchActivityPaused(this);
        if (app != null) app.dispatchActivityPostPaused(this);
    }

    protected void performStop() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreStopped(this);
        onStop();
        getFragmentManager().dispatchStop();
        if (app != null) app.dispatchActivityStopped(this);
        if (app != null) app.dispatchActivityPostStopped(this);
    }

    protected void performDestroy() {
        Application app = getApplication();
        if (app != null) app.dispatchActivityPreDestroyed(this);
        getFragmentManager().dispatchDestroy();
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

    protected void onRestoreInstanceState(Bundle savedInstanceState) {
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

    @SuppressWarnings("unchecked")
    public final <T extends View> T requireViewById(int id) {
        T view = (T) findViewById(id);
        if (view == null) {
            throw new IllegalArgumentException("ID does not reference a View inside this Activity");
        }
        return view;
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

    /** AOSP Activity.getWindowManager：窗口系统服务（VM 桥接 WindowManager）。 */
    public WindowManager getWindowManager() {
        Window window = mWindow != null ? mWindow : getWindow();
        return window != null ? window.getWindowManager() : null;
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

    protected void onNewIntent(Intent intent) {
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

    private android.widget.Toolbar mActionBarToolbar;

    public void setTitle(CharSequence title) {
        mTitle = title;
        if (mActionBarToolbar != null) {
            mActionBarToolbar.setTitle(title);
            return;
        }
        Window window = mWindow != null ? mWindow : getWindow();
        if (window != null) window.updateActionBarTitle(title);
    }

    /** AOSP Activity.setActionBar(Toolbar)：将布局内的 Toolbar 作为窗口 ActionBar。 */
    public void setActionBar(android.widget.Toolbar toolbar) {
        mActionBarToolbar = toolbar;
        if (toolbar == null) return;
        if (mTitle == null || mTitle.length() == 0) ensureDefaultTitle();
        toolbar.setTitle(mTitle);
    }

    public void setTitle(int titleId) {
        setTitle(getText(titleId));
    }

    public ActionBar getActionBar() {
        Window window = getWindow();
        return window != null ? window.getActionBar() : null;
    }

    /** AOSP Activity.requestWindowFeature：在 setContentView/decor 安装前写入窗口特性。 */
    public boolean requestWindowFeature(int featureId) {
        Window window = getWindow();
        return window != null && window.requestFeature(featureId);
    }

    public void setProgressBarIndeterminate(boolean indeterminate) {
    }

    public void setProgressBarIndeterminateVisibility(boolean visible) {
    }

    public final CharSequence getTitle() {
        return mTitle;
    }

    /** AOSP ActivityThread：窗口默认标题来自 ActivityInfo label（回落应用 label）。 */
    public void ensureDefaultTitle() {
        if (mTitle != null && mTitle.length() > 0) return;
        try {
            PackageManager pm = getPackageManager();
            CharSequence label = null;
            ComponentName component = getComponentName();
            if (pm != null && component != null) {
                try {
                    ActivityInfo activityInfo =
                            pm.getActivityInfo(component, 0);
                    if (activityInfo != null) {
                        label = activityInfo.loadLabel(pm);
                    }
                } catch (Throwable ignored) {
                    label = null;
                }
            }
            if (label == null || label.length() == 0) {
                ApplicationInfo info = getApplicationInfo();
                if (info != null && pm != null
                        && (info.nonLocalizedLabel != null || info.labelRes != 0)) {
                    label = info.loadLabel(pm);
                }
            }
            if (label == null || label.length() == 0) {
                // 清单未声明 label 时，AOSP ActivityInfo.loadLabel 回退到组件类名。
                if (component != null) label = component.getClassName();
            }
            if (label != null && label.length() > 0) {
                mTitle = label;
                if (mWindow != null) mWindow.updateActionBarTitle(mTitle);
            }
        } catch (Throwable ignored) {
        }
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

    /** AOSP Activity.isInMultiWindowMode：VM 会话窗口始终全屏，非多窗口。 */
    public boolean isInMultiWindowMode() {
        return false;
    }

    /** AOSP Activity.isInPictureInPictureMode：VM 无 PiP。 */
    public boolean isInPictureInPictureMode() {
        return false;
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

    /** AOSP：把任务移到后台；VM 以会话根 Activity 为任务根，无宿主任务栈可迁移。 */
    public boolean moveTaskToBack(boolean nonRoot) {
        return false;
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

    // ---- AOSP Activity 的 Window.Callback / 菜单回调语义 ----
    // androidx ComponentActivity.onMenuItemSelected 会 invoke-super 到
    // android.app.Activity.onMenuItemSelected；AOSP Activity 在此按 featureId
    // 分发到 onOptionsItemSelected/onContextItemSelected。缺失时 Toolbar /
    // ActionBar 菜单项回调链在基类被截断。

    public boolean onCreateOptionsMenu(Menu menu) {
        return true;
    }

    public boolean onPrepareOptionsMenu(Menu menu) {
        return true;
    }

    public boolean onOptionsItemSelected(MenuItem item) {
        return false;
    }

    public boolean onContextItemSelected(MenuItem item) {
        return false;
    }

    public void onOptionsMenuClosed(Menu menu) {
    }

    public void openOptionsMenu() {
    }

    public void closeOptionsMenu() {
    }

    public void invalidateOptionsMenu() {
    }

    @Override
    public boolean onCreatePanelMenu(int featureId, Menu menu) {
        if (featureId == Window.FEATURE_OPTIONS_PANEL) {
            return onCreateOptionsMenu(menu);
        }
        return false;
    }

    @Override
    public boolean onPreparePanel(int featureId, View view, Menu menu) {
        if (featureId == Window.FEATURE_OPTIONS_PANEL) {
            return onPrepareOptionsMenu(menu);
        }
        return true;
    }

    @Override
    public boolean onMenuItemSelected(int featureId, MenuItem item) {
        if (featureId == Window.FEATURE_OPTIONS_PANEL) {
            return onOptionsItemSelected(item);
        }
        if (featureId == Window.FEATURE_CONTEXT_MENU) {
            return onContextItemSelected(item);
        }
        return false;
    }

    @Override
    public boolean onMenuOpened(int featureId, Menu menu) {
        return true;
    }

    @Override
    public void onPanelClosed(int featureId, Menu menu) {
        if (featureId == Window.FEATURE_OPTIONS_PANEL) {
            onOptionsMenuClosed(menu);
        }
    }

    @Override
    public View onCreatePanelView(int featureId) {
        return null;
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        return false;
    }

    @Override
    public boolean dispatchKeyShortcutEvent(KeyEvent event) {
        return false;
    }

    @Override
    public boolean dispatchTrackballEvent(MotionEvent event) {
        return false;
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        return false;
    }

    @Override
    public boolean dispatchPopulateAccessibilityEvent(AccessibilityEvent event) {
        return false;
    }

    @Override
    public void onWindowAttributesChanged(WindowManager.LayoutParams attrs) {
    }

    @Override
    public void onContentChanged() {
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
    }

    @Override
    public void onAttachedToWindow() {
    }

    @Override
    public void onDetachedFromWindow() {
    }

    public boolean onSearchRequested() {
        return false;
    }

    public boolean onSearchRequested(AccessibilityEvent searchEvent) {
        return false;
    }

    @Override
    public ActionMode onWindowStartingActionMode(ActionMode.Callback callback) {
        return null;
    }

    @Override
    public void onActionModeStarted(ActionMode mode) {
    }

    @Override
    public void onActionModeFinished(ActionMode mode) {
    }
}
