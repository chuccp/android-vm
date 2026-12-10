package android.view;

import android.graphics.Insets;
import android.os.CancellationSignal;

import java.util.ArrayList;

/** WindowInsetsController 的 VM no-op 实现（系统栏状态本地记录）。 */
class WindowInsetsControllerImpl implements WindowInsetsController {
    private int mBehavior;
    private int mAppearance;
    private int mVisibleTypes = TYPE_STATUS_BARS | TYPE_NAVIGATION_BARS | TYPE_IME;
    private final ArrayList<OnControllableInsetsChangedListener> mListeners =
            new ArrayList<OnControllableInsetsChangedListener>();

    @Override
    public void show(int types) {
        VmHostWindowInsets.show(types);
        int next = mVisibleTypes | types;
        if (next != mVisibleTypes) {
            mVisibleTypes = next;
            notifyChanged(types);
        }
    }

    @Override
    public void hide(int types) {
        VmHostWindowInsets.hide(types);
        int next = mVisibleTypes & ~types;
        if (next != mVisibleTypes) {
            mVisibleTypes = next;
            notifyChanged(types);
        }
    }

    @Override
    public int getSystemBarsBehavior() {
        return mBehavior;
    }

    @Override
    public void setSystemBarsBehavior(int behavior) {
        mBehavior = behavior;
    }

    @Override
    public void setSystemBarsAppearance(int appearance, int mask) {
        VmHostWindowInsets.appearance(appearance, mask);
        mAppearance = (mAppearance & ~mask) | (appearance & mask);
    }

    @Override
    public int getSystemBarsAppearance() {
        return mAppearance;
    }

    @Override
    public void addOnControllableInsetsChangedListener(
            OnControllableInsetsChangedListener listener) {
        if (listener != null && !mListeners.contains(listener)) {
            mListeners.add(listener);
            listener.onControllableInsetsChanged(this, TYPE_SYSTEM_BARS | TYPE_IME);
        }
    }

    @Override
    public void removeOnControllableInsetsChangedListener(
            OnControllableInsetsChangedListener listener) {
        mListeners.remove(listener);
    }

    @Override
    public void controlWindowInsetsAnimation(int types, long durationMillis,
            android.view.animation.Interpolator interpolator,
            CancellationSignal cancellationSignal,
            WindowInsetsAnimationControlListener listener) {
        if (listener == null) throw new NullPointerException("listener");
        if (durationMillis < 0) throw new IllegalArgumentException("durationMillis < 0");
        if (cancellationSignal != null && cancellationSignal.isCanceled()) {
            listener.onCancelled(null);
            return;
        }
        final Controller controller = new Controller(types, this, listener);
        if (cancellationSignal != null) {
            cancellationSignal.setOnCancelListener(new CancellationSignal.OnCancelListener() {
                @Override public void onCancel() { controller.cancel(); }
            });
        }
        listener.onReady(controller, types);
    }

    private void notifyChanged(int types) {
        for (OnControllableInsetsChangedListener listener :
                new ArrayList<OnControllableInsetsChangedListener>(mListeners)) {
            listener.onControllableInsetsChanged(this, types);
        }
    }

    private static final class Controller implements WindowInsetsAnimationController {
        private final int types;
        private final WindowInsetsControllerImpl owner;
        private final WindowInsetsAnimationControlListener listener;
        private Insets currentInsets = Insets.NONE;
        private float currentAlpha = 1f;
        private float currentFraction;
        private boolean finished;
        private boolean cancelled;

        Controller(int types, WindowInsetsControllerImpl owner,
                   WindowInsetsAnimationControlListener listener) {
            this.types = types;
            this.owner = owner;
            this.listener = listener;
        }
        @Override public void finish(boolean shown) {
            if (finished || cancelled) return;
            finished = true;
            if (shown) owner.show(types); else owner.hide(types);
            listener.onFinished(this);
        }
        @Override public float getCurrentAlpha() { return currentAlpha; }
        @Override public float getCurrentFraction() { return currentFraction; }
        @Override public Insets getCurrentInsets() { return currentInsets; }
        @Override public Insets getHiddenStateInsets() { return Insets.NONE; }
        @Override public Insets getShownStateInsets() { return Insets.NONE; }
        @Override public int getTypes() { return types; }
        @Override public boolean isCancelled() { return cancelled; }
        @Override public boolean isFinished() { return finished; }
        @Override public boolean isReady() { return !finished && !cancelled; }
        @Override public void setInsetsAndAlpha(Insets insets, float alpha, float fraction) {
            if (!isReady()) throw new IllegalStateException("Animation is not ready");
            currentInsets = insets == null ? Insets.NONE : insets;
            currentAlpha = Math.max(0f, Math.min(1f, alpha));
            currentFraction = Math.max(0f, Math.min(1f, fraction));
        }
        void cancel() {
            if (finished || cancelled) return;
            cancelled = true;
            listener.onCancelled(this);
        }
    }
}
