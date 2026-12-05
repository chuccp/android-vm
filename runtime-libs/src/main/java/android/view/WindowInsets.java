package android.view;

import android.graphics.Rect;
import android.graphics.Insets;
import com.dexvm.runtime.Host;

/**
 * 窗口嵌入（AOSP android.view.WindowInsets 公开面；§31.7 C 档 lib POJO——嵌入
 * 矩形字段态）。
 */
public class WindowInsets {

    public static final class Side {
        public static final int LEFT = 1;
        public static final int TOP = 2;
        public static final int RIGHT = 4;
        public static final int BOTTOM = 8;
        public static int all() { return LEFT | TOP | RIGHT | BOTTOM; }
    }

    public static final int SIDE_LEFT = 1;
    public static final int SIDE_TOP = 2;
    public static final int SIDE_RIGHT = 4;
    public static final int SIDE_BOTTOM = 8;
    public static final int SIDE_ALL = 15;

    private final Rect mSystemWindowInsets = new Rect();
    private final Rect mStableInsets = new Rect();
    private final Rect mDisplayCutout = new Rect();
    private boolean mConsumed;
    private boolean mUseHostInsets;

    public WindowInsets() {
        this.mUseHostInsets = true;
    }

    public WindowInsets(WindowInsets source) {
        if (source != null) {
            this.mSystemWindowInsets.set(source.mSystemWindowInsets);
            this.mStableInsets.set(source.mStableInsets);
            this.mDisplayCutout.set(source.mDisplayCutout);
            this.mConsumed = source.mConsumed;
            this.mUseHostInsets = source.mUseHostInsets;
        }
    }

    public WindowInsets(Rect systemWindowInsets) {
        if (systemWindowInsets != null) this.mSystemWindowInsets.set(systemWindowInsets);
    }

    public int getSystemWindowInsetLeft() {
        return this.mUseHostInsets ? hostInset("window.insetsLeft") : this.mSystemWindowInsets.left;
    }

    public int getSystemWindowInsetTop() {
        return this.mUseHostInsets ? hostInset("window.insetsTop") : this.mSystemWindowInsets.top;
    }

    public int getSystemWindowInsetRight() {
        return this.mUseHostInsets ? hostInset("window.insetsRight") : this.mSystemWindowInsets.right;
    }

    public int getSystemWindowInsetBottom() {
        return this.mUseHostInsets
                ? hostInset("window.insetsBottom") : this.mSystemWindowInsets.bottom;
    }

    public boolean hasSystemWindowInsets() {
        return getSystemWindowInsetLeft() != 0 || getSystemWindowInsetTop() != 0
                || getSystemWindowInsetRight() != 0 || getSystemWindowInsetBottom() != 0;
    }

    public int getStableInsetLeft() {
        return this.mUseHostInsets ? getSystemWindowInsetLeft() : this.mStableInsets.left;
    }

    public int getStableInsetTop() {
        return this.mUseHostInsets ? getSystemWindowInsetTop() : this.mStableInsets.top;
    }

    public int getStableInsetRight() {
        return this.mUseHostInsets ? getSystemWindowInsetRight() : this.mStableInsets.right;
    }

    public int getStableInsetBottom() {
        return this.mUseHostInsets ? getSystemWindowInsetBottom() : this.mStableInsets.bottom;
    }

    public boolean hasStableInsets() {
        return getStableInsetLeft() != 0 || getStableInsetTop() != 0
                || getStableInsetRight() != 0 || getStableInsetBottom() != 0;
    }

    public boolean isConsumed() {
        return this.mConsumed;
    }

    public WindowInsets consumeSystemWindowInsets() {
        this.mSystemWindowInsets.setEmpty();
        this.mUseHostInsets = false;
        return this;
    }

    public WindowInsets consumeStableInsets() {
        this.mStableInsets.setEmpty();
        this.mUseHostInsets = false;
        return this;
    }

    public WindowInsets replaceSystemWindowInsets(int left, int top, int right, int bottom) {
        this.mUseHostInsets = false;
        this.mSystemWindowInsets.set(left, top, right, bottom);
        return this;
    }

    public WindowInsets replaceSystemWindowInsets(Rect systemWindowInsets) {
        if (systemWindowInsets != null) {
            this.mUseHostInsets = false;
            this.mSystemWindowInsets.set(systemWindowInsets);
        }
        return this;
    }

    public WindowInsets inset(Rect insets) {
        WindowInsets result = new WindowInsets(this);
        if (insets != null) {
            result.mUseHostInsets = false;
            result.mSystemWindowInsets.set(
                    getSystemWindowInsetLeft() + insets.left,
                    getSystemWindowInsetTop() + insets.top,
                    getSystemWindowInsetRight() + insets.right,
                    getSystemWindowInsetBottom() + insets.bottom);
        }
        return result;
    }

    public Rect getSystemWindowInsets() {
        return new Rect(getSystemWindowInsetLeft(), getSystemWindowInsetTop(),
                getSystemWindowInsetRight(), getSystemWindowInsetBottom());
    }

    public Insets getInsets(int typeMask) {
        boolean systemBars = (typeMask & (Type.statusBars() | Type.navigationBars()
                | Type.captionBar() | Type.systemGestures()
                | Type.mandatorySystemGestures())) != 0;
        boolean ime = (typeMask & Type.ime()) != 0;
        if (!systemBars && !ime) return Insets.NONE;
        int bottom = getSystemWindowInsetBottom();
        if (ime && mUseHostInsets) bottom = Math.max(bottom, hostInset("window.imeBottom"));
        return Insets.of(getSystemWindowInsetLeft(), getSystemWindowInsetTop(),
                getSystemWindowInsetRight(), bottom);
    }

    public Insets getInsetsIgnoringVisibility(int typeMask) {
        return getInsets(typeMask);
    }

    public boolean isVisible(int typeMask) {
        return true;
    }

    private static int hostInset(String key) {
        try {
            String value = Host.get(key);
            return value == null ? 0 : Integer.parseInt(value);
        } catch (Throwable ignored) {
            return 0;
        }
    }

    @Override
    public boolean equals(Object o) {
        return this == o;
    }

    @Override
    public int hashCode() {
        return System.identityHashCode(this);
    }

    @Override
    public String toString() {
        return "WindowInsets{" + this.mSystemWindowInsets.toShortString() + "}";
    }

    /** Insets type masks consumed by {@link WindowInsetsController}. */
    public static final class Type {
        private Type() {
        }

        public static int statusBars() {
            return 1;
        }

        public static int navigationBars() {
            return 2;
        }

        public static int captionBar() {
            return 4;
        }

        public static int systemBars() {
            return statusBars() | navigationBars();
        }

        public static int ime() {
            return 8;
        }

        public static int tappableElement() {
            return 16;
        }

        public static int mandatorySystemGestures() {
            return 32;
        }

        public static int systemGestures() {
            return 64;
        }

        public static int displayCutout() {
            return 128;
        }
    }

    /** 构建器（AOSP WindowInsets.Builder）。 */
    public static final class Builder {
        private final Rect mInsets = new Rect();

        public Builder() {
        }

        public Builder(WindowInsets insets) {
            if (insets != null) this.mInsets.set(insets.mSystemWindowInsets);
        }

        public Builder setSystemWindowInsets(Rect insets) {
            if (insets != null) this.mInsets.set(insets);
            return this;
        }

        public Builder setStableInsets(Rect insets) {
            return this;
        }

        public WindowInsets build() {
            return new WindowInsets(this.mInsets);
        }
    }
}
