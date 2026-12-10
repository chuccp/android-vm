package android.view;

/**
 * Narrow host seam used by the guest-owned View implementation.
 *
 * <p>View state and public semantics live in {@link View} and
 * {@link ViewGroup}. This class only forwards operations that need the VM,
 * window traversal, input registry, or graphics session.
 */
public final class VmViewHost {
    private VmViewHost() {
    }

    public static native void requestLayout(View view);

    public static native void invalidate(View view);

    public static native void measureHost(View view, int widthSpec, int heightSpec);

    public static native boolean post(View view, Runnable action, long delayMillis,
                                      boolean animation);

    public static native boolean removeCallbacks(View view, Runnable action);

    public static native boolean requestFocus(View view, int direction,
                                              android.graphics.Rect previouslyFocusedRect);

    public static native void clearFocus(View view);

    public static native boolean isFocused(View view);

    public static native boolean hasWindowFocus(View view);

    public static native void setEnabled(View view, boolean enabled);

    public static native void setClickableListener(View view, View.OnClickListener listener);

    public static native void setLongClickableListener(View view,
                                                       View.OnLongClickListener listener);

    public static native boolean performClick(View view);

    public static native boolean performLongClick(View view);

    public static native void setSelected(View view, boolean selected);

    public static native boolean isSelected(View view);

    public static native void setActivated(View view, boolean activated);

    public static native boolean isActivated(View view);

    public static native void setRotation(View view, float rotation);

    public static native float getRotation(View view);

    public static native void setContentDescription(View view, CharSequence description);

    public static native CharSequence getContentDescription(View view);

    public static native void setFitsSystemWindows(View view, boolean fits);

    public static native boolean getFitsSystemWindows(View view);

    public static native void setOnApplyWindowInsetsListener(
            View view, View.OnApplyWindowInsetsListener listener);

    public static native void requestApplyInsets(View view);

    public static native WindowInsets getRootWindowInsets(View view);

    public static native void setImportantForAccessibility(View view, int mode);

    public static native int getImportantForAccessibility(View view);

    public static native void setAccessibilityLiveRegion(View view, int mode);

    public static native int getAccessibilityLiveRegion(View view);

    public static native void setBackground(View view,
                                            android.graphics.drawable.Drawable drawable);

    public static native android.graphics.drawable.Drawable getBackground(View view);

    public static native void setBackgroundResource(View view, int resourceId);

    public static native boolean dispatchTouchEvent(View view, MotionEvent event);

    public static native boolean dispatchKeyEvent(View view, KeyEvent event);

    public static native boolean dispatchGenericMotionEvent(View view, MotionEvent event);

    public static native void startAnimation(View view,
                                             android.view.animation.Animation animation);

    public static native android.view.animation.Animation getAnimation(View view);

    public static native void clearAnimation(View view);
}
