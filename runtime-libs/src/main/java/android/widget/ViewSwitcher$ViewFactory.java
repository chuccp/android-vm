package android.widget;

import android.view.View;

/**
 * Binary-compatible top-level declaration for the SDK nested
 * {@code ViewSwitcher.ViewFactory} interface. The VM class manifest supplies
 * the runtime class; declaring it separately avoids D8 nest-mate coupling
 * between the packaged outer class and the built-in interface.
 */
public interface ViewSwitcher$ViewFactory {
    View makeView();
}
