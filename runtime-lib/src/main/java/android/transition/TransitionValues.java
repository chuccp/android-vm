package android.transition;

import android.view.View;

import java.util.HashMap;
import java.util.Map;

/** Values captured for a view participating in a transition. */
public class TransitionValues {
    public final Map<String, Object> values = new HashMap<String, Object>();
    public View view;

    public TransitionValues() {
    }

    public TransitionValues(View view) {
        this.view = view;
    }
}