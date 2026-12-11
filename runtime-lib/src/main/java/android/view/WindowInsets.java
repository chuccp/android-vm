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
    private final boolean consumed;
    private Insets systemGestureInsets = Insets.NONE;
    private Insets mandatorySystemGestureInsets = Insets.NONE;
    private Insets tappableElementInsets = Insets.NONE;
    private Insets stableInsets = Insets.NONE;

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
            systemGestureInsets = other.systemGestureInsets;
            mandatorySystemGestureInsets =
                    other.mandatorySystemGestureInsets;
            tappableElementInsets = other.tappableElementInsets;
            stableInsets = other.stableInsets;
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
        return stableInsets.left;
    }

    public int getStableInsetTop() {
        return stableInsets.top;
    }

    public int getStableInsetRight() {
        return stableInsets.right;
    }

    public int getStableInsetBottom() {
        return stableInsets.bottom;
    }

    public Insets getInsets(int typeMask) {
        return Insets.NONE;
    }

    public Insets getInsetsIgnoringVisibility(int typeMask) {
        return Insets.NONE;
    }

    public Insets getSystemGestureInsets() {
        return systemGestureInsets;
    }

    public Insets getMandatorySystemGestureInsets() {
        return mandatorySystemGestureInsets;
    }

    public Insets getTappableElementInsets() {
        return tappableElementInsets;
    }

    public boolean isVisible(int typeMask) {
        return (typeMask & Type.ime()) == 0;
    }

    public boolean isRound() {
        return false;
    }

    public boolean isConsumed() {
        return consumed;
    }

    public WindowInsets consumeSystemWindowInsets() {
        return new WindowInsets(left, top, right, bottom, true);
    }

    public WindowInsets consumeStableInsets() {
        return new WindowInsets(left, top, right, bottom, true);
    }

    public WindowInsets consumeDisplayCutout() {
        return new WindowInsets(left, top, right, bottom, true);
    }

    public WindowInsets inset(int left, int top, int right, int bottom) {
        return new WindowInsets(left, top, right, bottom, consumed);
    }

    public WindowInsets replaceSystemWindowInsets(
            int left, int top, int right, int bottom) {
        return new WindowInsets(left, top, right, bottom, consumed);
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
            result.systemGestureInsets = systemGestureInsets;
            result.mandatorySystemGestureInsets = mandatorySystemGestureInsets;
            result.tappableElementInsets = tappableElementInsets;
            result.stableInsets = stableInsets;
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
