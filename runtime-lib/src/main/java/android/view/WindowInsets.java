package android.view;

import android.graphics.Insets;

/**
 * Guest-owned minimum WindowInsets semantics.
 *
 * <p>The platform class is not publicly constructible. Keeping this value type
 * in the VM prevents the reflection bridge from attempting to instantiate the
 * host's hidden framework implementation. System-bar visibility is still
 * forwarded to the host through {@link WindowInsetsController}.
 */
public final class WindowInsets {
    public static final WindowInsets CONSUMED =
            new WindowInsets(0, 0, 0, 0, true);

    private final int left;
    private final int top;
    private final int right;
    private final int bottom;
    private boolean consumed;

    // 原生桥（ViewGetRootWindowInsets）按宿主真实 WindowInsets 写入以下字段。
    // 拆成基本类型避免桥接时在 guest 堆上反复分配 Insets 对象。
    private int sysGestureLeft;
    private int sysGestureTop;
    private int sysGestureRight;
    private int sysGestureBottom;
    private int mandatoryLeft;
    private int mandatoryTop;
    private int mandatoryRight;
    private int mandatoryBottom;
    private int tappableLeft;
    private int tappableTop;
    private int tappableRight;
    private int tappableBottom;
    private int stableLeft;
    private int stableTop;
    private int stableRight;
    private int stableBottom;
    private int statusBarVisible = 1;
    private int navigationBarVisible = 1;

    public WindowInsets() {
        this(0, 0, 0, 0, false);
    }

    public WindowInsets(WindowInsets other) {
        this(other == null ? 0 : other.left,
                other == null ? 0 : other.top,
                other == null ? 0 : other.right,
                other == null ? 0 : other.bottom,
                other != null && other.consumed);
        if (other != null) {
            sysGestureLeft = other.sysGestureLeft;
            sysGestureTop = other.sysGestureTop;
            sysGestureRight = other.sysGestureRight;
            sysGestureBottom = other.sysGestureBottom;
            mandatoryLeft = other.mandatoryLeft;
            mandatoryTop = other.mandatoryTop;
            mandatoryRight = other.mandatoryRight;
            mandatoryBottom = other.mandatoryBottom;
            tappableLeft = other.tappableLeft;
            tappableTop = other.tappableTop;
            tappableRight = other.tappableRight;
            tappableBottom = other.tappableBottom;
            stableLeft = other.stableLeft;
            stableTop = other.stableTop;
            stableRight = other.stableRight;
            stableBottom = other.stableBottom;
            statusBarVisible = other.statusBarVisible;
            navigationBarVisible = other.navigationBarVisible;
        }
    }

    private WindowInsets(int left, int top, int right, int bottom,
                         boolean consumed) {
        this.left = Math.max(0, left);
        this.top = Math.max(0, top);
        this.right = Math.max(0, right);
        this.bottom = Math.max(0, bottom);
        this.consumed = consumed;
    }

    public Insets getSystemWindowInsets() {
        return Insets.of(left, top, right, bottom);
    }

    public Insets getStableInsets() {
        return Insets.of(stableLeft, stableTop, stableRight, stableBottom);
    }

    public DisplayCutout getDisplayCutout() {
        return null;
    }

    public int getSystemWindowInsetLeft() {
        return left;
    }

    public int getSystemWindowInsetTop() {
        return top;
    }

    public int getSystemWindowInsetRight() {
        return right;
    }

    public int getSystemWindowInsetBottom() {
        return bottom;
    }

    public int getStableInsetLeft() {
        return stableLeft;
    }

    public int getStableInsetTop() {
        return stableTop;
    }

    public int getStableInsetRight() {
        return stableRight;
    }

    public int getStableInsetBottom() {
        return stableBottom;
    }

    public Insets getInsets(int typeMask) {
        int l = 0, t = 0, r = 0, b = 0;
        boolean bars = (typeMask & (Type.STATUS_BARS | Type.NAVIGATION_BARS
                | Type.CAPTION_BAR)) != 0;
        if ((typeMask & Type.STATUS_BARS) != 0) {
            t = top;
        }
        if ((typeMask & Type.NAVIGATION_BARS) != 0) {
            b = bottom;
        }
        if ((typeMask & Type.DISPLAY_CUTOUT) != 0) {
            l = Math.max(l, left);
            t = Math.max(t, top);
            r = Math.max(r, right);
            b = Math.max(b, bottom);
        }
        if (bars) {
            l = Math.max(l, left);
            r = Math.max(r, right);
        }
        if ((typeMask & Type.SYSTEM_GESTURES) != 0) {
            l = Math.max(l, sysGestureLeft);
            t = Math.max(t, sysGestureTop);
            r = Math.max(r, sysGestureRight);
            b = Math.max(b, sysGestureBottom);
        }
        if ((typeMask & Type.MANDATORY_SYSTEM_GESTURES) != 0) {
            l = Math.max(l, mandatoryLeft);
            t = Math.max(t, mandatoryTop);
            r = Math.max(r, mandatoryRight);
            b = Math.max(b, mandatoryBottom);
        }
        if ((typeMask & Type.TAPPABLE_ELEMENT) != 0) {
            l = Math.max(l, tappableLeft);
            t = Math.max(t, tappableTop);
            r = Math.max(r, tappableRight);
            b = Math.max(b, tappableBottom);
        }
        return Insets.of(l, t, r, b);
    }

    public Insets getInsetsIgnoringVisibility(int typeMask) {
        int l = 0, t = 0, r = 0, b = 0;
        if ((typeMask & Type.STATUS_BARS) != 0) {
            t = Math.max(top, stableTop);
        }
        if ((typeMask & Type.NAVIGATION_BARS) != 0) {
            b = Math.max(bottom, stableBottom);
        }
        if ((typeMask & (Type.CAPTION_BAR | Type.DISPLAY_CUTOUT)) != 0) {
            l = Math.max(l, stableLeft);
            r = Math.max(r, stableRight);
            t = Math.max(t, stableTop);
            b = Math.max(b, stableBottom);
        }
        if ((typeMask & Type.SYSTEM_BARS) != 0) {
            l = Math.max(l, stableLeft);
            r = Math.max(r, stableRight);
        }
        if ((typeMask & Type.SYSTEM_GESTURES) != 0) {
            l = Math.max(l, sysGestureLeft);
            t = Math.max(t, sysGestureTop);
            r = Math.max(r, sysGestureRight);
            b = Math.max(b, sysGestureBottom);
        }
        if ((typeMask & Type.MANDATORY_SYSTEM_GESTURES) != 0) {
            l = Math.max(l, mandatoryLeft);
            t = Math.max(t, mandatoryTop);
            r = Math.max(r, mandatoryRight);
            b = Math.max(b, mandatoryBottom);
        }
        if ((typeMask & Type.TAPPABLE_ELEMENT) != 0) {
            l = Math.max(l, tappableLeft);
            t = Math.max(t, tappableTop);
            r = Math.max(r, tappableRight);
            b = Math.max(b, tappableBottom);
        }
        return Insets.of(l, t, r, b);
    }

    public Insets getSystemGestureInsets() {
        return Insets.of(sysGestureLeft, sysGestureTop, sysGestureRight,
                sysGestureBottom);
    }

    public Insets getMandatorySystemGestureInsets() {
        return Insets.of(mandatoryLeft, mandatoryTop, mandatoryRight,
                mandatoryBottom);
    }

    public Insets getTappableElementInsets() {
        return Insets.of(tappableLeft, tappableTop, tappableRight,
                tappableBottom);
    }

    public boolean isVisible(int typeMask) {
        if ((typeMask & Type.IME) != 0) return false;
        if ((typeMask & Type.STATUS_BARS) != 0 && statusBarVisible == 0) {
            return false;
        }
        if ((typeMask & Type.NAVIGATION_BARS) != 0 && navigationBarVisible == 0) {
            return false;
        }
        return true;
    }

    public boolean isRound() {
        return false;
    }

    public boolean isConsumed() {
        return consumed;
    }

    public WindowInsets consumeSystemWindowInsets() {
        WindowInsets copy = new WindowInsets(this);
        copy.consumed = true;
        return copy;
    }

    public WindowInsets consumeStableInsets() {
        WindowInsets copy = new WindowInsets(this);
        copy.consumed = true;
        return copy;
    }

    public WindowInsets consumeDisplayCutout() {
        WindowInsets copy = new WindowInsets(this);
        copy.consumed = true;
        return copy;
    }

    public WindowInsets inset(int left, int top, int right, int bottom) {
        WindowInsets out = new WindowInsets(
                Math.max(0, this.left - left),
                Math.max(0, this.top - top),
                Math.max(0, this.right - right),
                Math.max(0, this.bottom - bottom), consumed);
        out.sysGestureLeft = Math.max(0, sysGestureLeft - left);
        out.sysGestureTop = Math.max(0, sysGestureTop - top);
        out.sysGestureRight = Math.max(0, sysGestureRight - right);
        out.sysGestureBottom = Math.max(0, sysGestureBottom - bottom);
        out.mandatoryLeft = Math.max(0, mandatoryLeft - left);
        out.mandatoryTop = Math.max(0, mandatoryTop - top);
        out.mandatoryRight = Math.max(0, mandatoryRight - right);
        out.mandatoryBottom = Math.max(0, mandatoryBottom - bottom);
        out.tappableLeft = Math.max(0, tappableLeft - left);
        out.tappableTop = Math.max(0, tappableTop - top);
        out.tappableRight = Math.max(0, tappableRight - right);
        out.tappableBottom = Math.max(0, tappableBottom - bottom);
        out.stableLeft = Math.max(0, stableLeft - left);
        out.stableTop = Math.max(0, stableTop - top);
        out.stableRight = Math.max(0, stableRight - right);
        out.stableBottom = Math.max(0, stableBottom - bottom);
        out.statusBarVisible = statusBarVisible;
        out.navigationBarVisible = navigationBarVisible;
        return out;
    }

    public WindowInsets replaceSystemWindowInsets(
            int left, int top, int right, int bottom) {
        WindowInsets out = new WindowInsets(left, top, right, bottom,
                consumed);
        out.sysGestureLeft = sysGestureLeft;
        out.sysGestureTop = sysGestureTop;
        out.sysGestureRight = sysGestureRight;
        out.sysGestureBottom = sysGestureBottom;
        out.mandatoryLeft = mandatoryLeft;
        out.mandatoryTop = mandatoryTop;
        out.mandatoryRight = mandatoryRight;
        out.mandatoryBottom = mandatoryBottom;
        out.tappableLeft = tappableLeft;
        out.tappableTop = tappableTop;
        out.tappableRight = tappableRight;
        out.tappableBottom = tappableBottom;
        out.stableLeft = stableLeft;
        out.stableTop = stableTop;
        out.stableRight = stableRight;
        out.stableBottom = stableBottom;
        out.statusBarVisible = statusBarVisible;
        out.navigationBarVisible = navigationBarVisible;
        return out;
    }

    @Override
    public String toString() {
        return "WindowInsets{systemWindowInsets=" + getSystemWindowInsets()
                + " systemGestureInsets=" + getSystemGestureInsets()
                + " mandatorySystemGestureInsets="
                + getMandatorySystemGestureInsets()
                + " tappableElementInsets=" + getTappableElementInsets()
                + " stableInsets=" + getStableInsets()
                + " consumed=" + consumed + "}";
    }

    public static final class Builder {
        private Insets systemWindowInsets = Insets.NONE;
        private Insets systemGestureInsets = Insets.NONE;
        private Insets mandatorySystemGestureInsets = Insets.NONE;
        private Insets tappableElementInsets = Insets.NONE;
        private Insets stableInsets = Insets.NONE;

        public Builder() {
        }

        public Builder(WindowInsets insets) {
            if (insets == null) return;
            systemWindowInsets = Insets.of(insets.left, insets.top,
                    insets.right, insets.bottom);
            systemGestureInsets = insets.getSystemGestureInsets();
            mandatorySystemGestureInsets =
                    insets.getMandatorySystemGestureInsets();
            tappableElementInsets = insets.getTappableElementInsets();
            stableInsets = Insets.of(insets.getStableInsetLeft(),
                    insets.getStableInsetTop(), insets.getStableInsetRight(),
                    insets.getStableInsetBottom());
        }

        public Builder setSystemWindowInsets(Insets insets) {
            systemWindowInsets = insets == null ? Insets.NONE : insets;
            return this;
        }

        public Builder setSystemGestureInsets(Insets insets) {
            systemGestureInsets = insets == null ? Insets.NONE : insets;
            return this;
        }

        public Builder setMandatorySystemGestureInsets(Insets insets) {
            mandatorySystemGestureInsets =
                    insets == null ? Insets.NONE : insets;
            return this;
        }

        public Builder setTappableElementInsets(Insets insets) {
            tappableElementInsets = insets == null ? Insets.NONE : insets;
            return this;
        }

        public Builder setStableInsets(Insets insets) {
            stableInsets = insets == null ? Insets.NONE : insets;
            return this;
        }

        public Builder setInsets(int typeMask, Insets insets) {
            Insets value = insets == null ? Insets.NONE : insets;
            if ((typeMask & Type.SYSTEM_BARS) != 0
                    || (typeMask & Type.DISPLAY_CUTOUT) != 0) {
                systemWindowInsets = value;
            }
            if ((typeMask & Type.SYSTEM_GESTURES) != 0) {
                systemGestureInsets = value;
            }
            if ((typeMask & Type.MANDATORY_SYSTEM_GESTURES) != 0) {
                mandatorySystemGestureInsets = value;
            }
            if ((typeMask & Type.TAPPABLE_ELEMENT) != 0) {
                tappableElementInsets = value;
            }
            return this;
        }

        public Builder setInsetsIgnoringVisibility(int typeMask, Insets insets) {
            return setInsets(typeMask, insets);
        }

        public WindowInsets build() {
            WindowInsets result = new WindowInsets(systemWindowInsets.left,
                    systemWindowInsets.top, systemWindowInsets.right,
                    systemWindowInsets.bottom, false);
            result.sysGestureLeft = systemGestureInsets.left;
            result.sysGestureTop = systemGestureInsets.top;
            result.sysGestureRight = systemGestureInsets.right;
            result.sysGestureBottom = systemGestureInsets.bottom;
            result.mandatoryLeft = mandatorySystemGestureInsets.left;
            result.mandatoryTop = mandatorySystemGestureInsets.top;
            result.mandatoryRight = mandatorySystemGestureInsets.right;
            result.mandatoryBottom = mandatorySystemGestureInsets.bottom;
            result.tappableLeft = tappableElementInsets.left;
            result.tappableTop = tappableElementInsets.top;
            result.tappableRight = tappableElementInsets.right;
            result.tappableBottom = tappableElementInsets.bottom;
            result.stableLeft = stableInsets.left;
            result.stableTop = stableInsets.top;
            result.stableRight = stableInsets.right;
            result.stableBottom = stableInsets.bottom;
            return result;
        }
    }

    public static final class Type {
        public static final int STATUS_BARS = 1;
        public static final int NAVIGATION_BARS = 2;
        public static final int CAPTION_BAR = 4;
        public static final int IME = 8;
        public static final int SYSTEM_BARS = STATUS_BARS | NAVIGATION_BARS
                | CAPTION_BAR;
        public static final int DISPLAY_CUTOUT = 16;
        public static final int SYSTEM_GESTURES = 32;
        public static final int MANDATORY_SYSTEM_GESTURES = 64;
        public static final int TAPPABLE_ELEMENT = 128;

        private Type() {
        }

        public static int statusBars() {
            return STATUS_BARS;
        }

        public static int navigationBars() {
            return NAVIGATION_BARS;
        }

        public static int captionBar() {
            return CAPTION_BAR;
        }

        public static int systemBars() {
            return SYSTEM_BARS;
        }

        public static int ime() {
            return IME;
        }

        public static int displayCutout() {
            return DISPLAY_CUTOUT;
        }

        public static int systemGestures() {
            return SYSTEM_GESTURES;
        }

        public static int mandatorySystemGestures() {
            return MANDATORY_SYSTEM_GESTURES;
        }

        public static int tappableElement() {
            return TAPPABLE_ELEMENT;
        }
    }
}
