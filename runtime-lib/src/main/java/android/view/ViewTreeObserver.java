package android.view;

import java.util.ArrayList;
import java.util.List;

/**
 * 视图树观察者（AOSP android.view.ViewTreeObserver 公开面；§31.7 C 档 lib——
 * 监听器登记面；全局绘制/布局事件归桥接层）。
 */
public class ViewTreeObserver {

    public interface OnGlobalFocusChangeListener {
        void onGlobalFocusChanged(View oldFocus, View newFocus);
    }

    public interface OnGlobalLayoutListener {
        void onGlobalLayout();
    }

    public interface OnPreDrawListener {
        boolean onPreDraw();
    }

    public interface OnScrollChangedListener {
        void onScrollChanged();
    }

    public interface OnTouchModeChangeListener {
        void onTouchModeChanged(boolean isInTouchMode);
    }

    public interface OnDrawListener {
        void onDraw();
    }

    public interface OnWindowAttachListener {
        void onWindowAttached();

        void onWindowDetached();
    }

    public interface OnWindowFocusChangeListener {
        void onWindowFocusChanged(boolean hasWindowFocus);
    }

    public interface OnWindowVisibilityChangeListener {
        void onWindowVisibilityChanged(int visibility);
    }

    private final List<OnGlobalLayoutListener> mOnGlobalLayoutListeners =
            new ArrayList<OnGlobalLayoutListener>();
    private final List<OnPreDrawListener> mOnPreDrawListeners =
            new ArrayList<OnPreDrawListener>();
    private final List<OnDrawListener> mOnDrawListeners = new ArrayList<OnDrawListener>();
    private final List<OnScrollChangedListener> mOnScrollChangedListeners =
            new ArrayList<OnScrollChangedListener>();
    private final List<OnWindowFocusChangeListener> mOnWindowFocusChangeListeners =
            new ArrayList<OnWindowFocusChangeListener>();
    private final List<OnWindowAttachListener> mOnWindowAttachListeners =
            new ArrayList<OnWindowAttachListener>();
    private final List<OnTouchModeChangeListener> mOnTouchModeChangeListeners =
            new ArrayList<OnTouchModeChangeListener>();
    private final List<OnGlobalFocusChangeListener> mOnGlobalFocusChangeListeners =
            new ArrayList<OnGlobalFocusChangeListener>();
    private final List<OnWindowVisibilityChangeListener> mOnWindowVisibilityChangeListeners =
            new ArrayList<OnWindowVisibilityChangeListener>();
    private final List<Runnable> mFrameCommitCallbacks = new ArrayList<Runnable>();
    private boolean mAlive = true;

    public ViewTreeObserver() {
    }

    public void merge(ViewTreeObserver observer) {
        if (observer == null) return;
        mOnGlobalFocusChangeListeners.addAll(observer.mOnGlobalFocusChangeListeners);
        mOnGlobalLayoutListeners.addAll(observer.mOnGlobalLayoutListeners);
        mOnPreDrawListeners.addAll(observer.mOnPreDrawListeners);
        mOnDrawListeners.addAll(observer.mOnDrawListeners);
        mOnScrollChangedListeners.addAll(observer.mOnScrollChangedListeners);
        mOnWindowFocusChangeListeners.addAll(observer.mOnWindowFocusChangeListeners);
        mOnWindowAttachListeners.addAll(observer.mOnWindowAttachListeners);
        mOnTouchModeChangeListeners.addAll(observer.mOnTouchModeChangeListeners);
        mOnWindowVisibilityChangeListeners.addAll(
                observer.mOnWindowVisibilityChangeListeners);
    }

    public boolean isAlive() {
        return this.mAlive;
    }

    public void addOnGlobalFocusChangeListener(OnGlobalFocusChangeListener listener) {
        if (listener != null && !mOnGlobalFocusChangeListeners.contains(listener)) {
            mOnGlobalFocusChangeListeners.add(listener);
        }
    }

    public void removeOnGlobalFocusChangeListener(OnGlobalFocusChangeListener listener) {
        mOnGlobalFocusChangeListeners.remove(listener);
    }

    public void addOnGlobalLayoutListener(OnGlobalLayoutListener listener) {
        this.mOnGlobalLayoutListeners.add(listener);
    }

    @Deprecated
    public void removeGlobalOnLayoutListener(OnGlobalLayoutListener listener) {
        this.mOnGlobalLayoutListeners.remove(listener);
    }

    public void removeOnGlobalLayoutListener(OnGlobalLayoutListener listener) {
        this.mOnGlobalLayoutListeners.remove(listener);
    }

    public void addOnPreDrawListener(OnPreDrawListener listener) {
        if (listener != null) this.mOnPreDrawListeners.add(listener);
    }

    public void removeOnPreDrawListener(OnPreDrawListener listener) {
        if (listener != null) this.mOnPreDrawListeners.remove(listener);
    }

    public void addOnDrawListener(OnDrawListener listener) {
        this.mOnDrawListeners.add(listener);
    }

    public void removeOnDrawListener(OnDrawListener listener) {
        this.mOnDrawListeners.remove(listener);
    }

    public void addOnScrollChangedListener(OnScrollChangedListener listener) {
        this.mOnScrollChangedListeners.add(listener);
    }

    public void removeOnScrollChangedListener(OnScrollChangedListener listener) {
        this.mOnScrollChangedListeners.remove(listener);
    }

    public void addOnTouchModeChangeListener(OnTouchModeChangeListener listener) {
        if (listener != null && !mOnTouchModeChangeListeners.contains(listener)) {
            mOnTouchModeChangeListeners.add(listener);
        }
    }

    public void removeOnTouchModeChangeListener(OnTouchModeChangeListener listener) {
        mOnTouchModeChangeListeners.remove(listener);
    }

    public void addOnWindowAttachListener(OnWindowAttachListener listener) {
        if (listener != null && !mOnWindowAttachListeners.contains(listener)) {
            mOnWindowAttachListeners.add(listener);
        }
    }

    public void removeOnWindowAttachListener(OnWindowAttachListener listener) {
        mOnWindowAttachListeners.remove(listener);
    }

    public void addOnWindowFocusChangeListener(OnWindowFocusChangeListener listener) {
        this.mOnWindowFocusChangeListeners.add(listener);
    }

    public void removeOnWindowFocusChangeListener(OnWindowFocusChangeListener listener) {
        this.mOnWindowFocusChangeListeners.remove(listener);
    }

    public void addOnWindowVisibilityChangeListener(
            OnWindowVisibilityChangeListener listener) {
        if (listener != null && !mOnWindowVisibilityChangeListeners.contains(listener)) {
            mOnWindowVisibilityChangeListeners.add(listener);
        }
    }

    public void removeOnWindowVisibilityChangeListener(
            OnWindowVisibilityChangeListener listener) {
        mOnWindowVisibilityChangeListeners.remove(listener);
    }

    public void dispatchOnGlobalFocusChange(View oldFocus, View newFocus) {
        for (OnGlobalFocusChangeListener listener
                : new ArrayList<OnGlobalFocusChangeListener>(mOnGlobalFocusChangeListeners)) {
            listener.onGlobalFocusChanged(oldFocus, newFocus);
        }
    }

    public void dispatchOnGlobalLayout() {
        for (OnGlobalLayoutListener listener
                : new ArrayList<OnGlobalLayoutListener>(this.mOnGlobalLayoutListeners)) {
            listener.onGlobalLayout();
        }
    }

    public boolean dispatchOnPreDraw() {
        boolean cancelDraw = false;
        int n = this.mOnPreDrawListeners.size();
        for (int i = 0; i < n; i++) {
            OnPreDrawListener listener = this.mOnPreDrawListeners.get(i);
            boolean keep = listener.onPreDraw();
            if (n > 0 && i < 4) {
                android.util.Log.i("NestVmVto", "preDraw " + listener.getClass().getName() + " keep=" + keep + " total=" + n);
            }
            cancelDraw |= !keep;
        }
        return !cancelDraw;
    }

    public void dispatchOnDraw() {
        for (OnDrawListener listener
                : new ArrayList<OnDrawListener>(this.mOnDrawListeners)) {
            listener.onDraw();
        }
        if (!mFrameCommitCallbacks.isEmpty()) {
            List<Runnable> callbacks = new ArrayList<Runnable>(mFrameCommitCallbacks);
            mFrameCommitCallbacks.clear();
            for (Runnable callback : callbacks) {
                callback.run();
            }
        }
    }

    public void dispatchOnScrollChanged() {
        for (OnScrollChangedListener listener
                : new ArrayList<OnScrollChangedListener>(this.mOnScrollChangedListeners)) {
            listener.onScrollChanged();
        }
    }

    public void dispatchOnWindowFocusChange(boolean hasWindowFocus) {
        for (OnWindowFocusChangeListener listener
                : new ArrayList<OnWindowFocusChangeListener>(this.mOnWindowFocusChangeListeners)) {
            listener.onWindowFocusChanged(hasWindowFocus);
        }
    }

    public void dispatchOnWindowAttach(boolean attached) {
        for (OnWindowAttachListener listener
                : new ArrayList<OnWindowAttachListener>(mOnWindowAttachListeners)) {
            if (attached) listener.onWindowAttached();
            else listener.onWindowDetached();
        }
    }

    public void dispatchOnTouchModeChanged(boolean inTouchMode) {
        for (OnTouchModeChangeListener listener
                : new ArrayList<OnTouchModeChangeListener>(mOnTouchModeChangeListeners)) {
            listener.onTouchModeChanged(inTouchMode);
        }
    }

    public void dispatchOnWindowVisibilityChanged(int visibility) {
        for (OnWindowVisibilityChangeListener listener
                : new ArrayList<OnWindowVisibilityChangeListener>(
                        mOnWindowVisibilityChangeListeners)) {
            listener.onWindowVisibilityChanged(visibility);
        }
    }

    public void registerFrameCommitCallback(Runnable callback) {
        if (callback != null) mFrameCommitCallbacks.add(callback);
    }

    public void unregisterFrameCommitCallback(Runnable callback) {
        mFrameCommitCallbacks.remove(callback);
    }

    public void requestFitSystemWindows() {
        dispatchOnGlobalLayout();
    }
}
