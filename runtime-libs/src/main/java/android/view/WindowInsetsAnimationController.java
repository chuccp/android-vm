package android.view;

import android.graphics.Insets;

/** Mutable state exposed while an application drives a system-bar inset animation. */
public interface WindowInsetsAnimationController {
    void finish(boolean shown);
    float getCurrentAlpha();
    float getCurrentFraction();
    Insets getCurrentInsets();
    Insets getHiddenStateInsets();
    Insets getShownStateInsets();
    int getTypes();
    boolean isCancelled();
    boolean isFinished();
    default boolean isReady() { return !isFinished() && !isCancelled(); }
    void setInsetsAndAlpha(Insets insets, float alpha, float fraction);
}
