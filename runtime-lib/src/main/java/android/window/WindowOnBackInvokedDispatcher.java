package android.window;

import java.util.ArrayList;
import java.util.List;

/**
 * AOSP WindowOnBackInvokedDispatcher 公开面投影：维护已注册回调表；
 * 返回键事件由宿主持有的 Window/Activity 桥在 dispatchOnBackPressed 时触发。
 */
public class WindowOnBackInvokedDispatcher implements OnBackInvokedDispatcher {
    private final List<OnBackInvokedCallback> mCallbacks = new ArrayList<>();

    public WindowOnBackInvokedDispatcher() {
    }

    @Override
    public void registerOnBackInvokedCallback(int priority, OnBackInvokedCallback callback) {
        if (callback != null) mCallbacks.add(callback);
    }

    @Override
    public void unregisterOnBackInvokedCallback(OnBackInvokedCallback callback) {
        if (callback != null) mCallbacks.remove(callback);
    }

    public void dispatchOnBackInvoked() {
        for (int i = mCallbacks.size() - 1; i >= 0; i--) {
            OnBackInvokedCallback cb = mCallbacks.get(i);
            if (cb != null) cb.onBackInvoked();
        }
    }
}