package android.content;

import java.util.ArrayList;
import java.util.List;

/** Minimal Android IntentFilter runtime implementation. */
public class IntentFilter {
    private final List<String> actions = new ArrayList<>();
    private final List<String> categories = new ArrayList<>();
    private final List<String> dataSchemes = new ArrayList<>();
    private final List<String> dataTypes = new ArrayList<>();
    private int priority;

    public IntentFilter() {
    }

    public IntentFilter(String action) {
        addAction(action);
    }

    public IntentFilter(IntentFilter other) {
        if (other != null) {
            actions.addAll(other.actions);
            categories.addAll(other.categories);
            priority = other.priority;
        }
    }

    public final void addAction(String action) {
        if (action != null && !actions.contains(action)) actions.add(action);
    }

    public final void addCategory(String category) {
        if (category != null && !categories.contains(category)) categories.add(category);
    }

    public final void addDataScheme(String scheme) {
        if (scheme != null && !dataSchemes.contains(scheme)) dataSchemes.add(scheme);
    }

    public final void addDataSchemeSpecificPart(String ssp, int type) {
    }

    public final void addDataAuthority(String host, String port) {
    }

    public final void addDataType(String type) {
        if (type != null && !dataTypes.contains(type)) dataTypes.add(type);
    }

    public final void addDataPath(String path, int type) {
    }

    public final int countDataSchemes() {
        return dataSchemes.size();
    }

    public final String getDataScheme(int index) {
        return dataSchemes.get(index);
    }

    public final boolean hasDataScheme(String scheme) {
        return scheme != null && dataSchemes.contains(scheme);
    }

    public final int countActions() {
        return actions.size();
    }

    public final String getAction(int index) {
        return actions.get(index);
    }

    public final boolean hasAction(String action) {
        return action != null && actions.contains(action);
    }

    public final int countCategories() {
        return categories.size();
    }

    public final String getCategory(int index) {
        return categories.get(index);
    }

    public final boolean hasCategory(String category) {
        return category != null && categories.contains(category);
    }

    public final void setPriority(int priority) {
        this.priority = priority;
    }

    public final int getPriority() {
        return priority;
    }

    public final String getAction() {
        return actions.isEmpty() ? null : actions.get(0);
    }
}
