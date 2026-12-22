package android.view.translation;

import android.view.View;

/** Minimal AOSP surface for android.view.translation.ViewTranslationCallback. */
public interface ViewTranslationCallback {
    boolean onShowTranslation(View view);
    boolean onHideTranslation(View view);
    boolean onClearTranslation(View view);
}
