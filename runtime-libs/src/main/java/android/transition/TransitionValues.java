package android.transition;

import android.view.View;

import java.util.LinkedHashMap;
import java.util.Map;

/** Property values captured for a view at one end of a transition. */
public class TransitionValues {
    public final Map<String, Object> values = new LinkedHashMap<>();
    public View view;

    public TransitionValues() {}

    public TransitionValues(View view) {
        this.view = view;
    }

    @Override
    public boolean equals(Object object) {
        if (!(object instanceof TransitionValues)) return false;
        TransitionValues other = (TransitionValues) object;
        return view == other.view && values.equals(other.values);
    }

    @Override
    public int hashCode() {
        return System.identityHashCode(view) * 31 + values.hashCode();
    }
}
