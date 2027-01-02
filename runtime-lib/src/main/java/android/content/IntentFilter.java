package android.content;

import android.net.Uri;
import android.os.Parcel;
import java.util.ArrayList;
import java.util.List;
import java.util.Set;

/** Minimal Android IntentFilter runtime implementation. */
public class IntentFilter {
    public static final int MATCH_ADJUSTMENT_NORMAL = 0x8000;
    public static final int MATCH_CATEGORY_EMPTY = 0x01000000;
    public static final int MATCH_CATEGORY_SCHEME = 0x02000000;
    public static final int MATCH_CATEGORY_HOST = 0x03000000;
    public static final int MATCH_CATEGORY_PORT = 0x04000000;
    public static final int MATCH_CATEGORY_PATH = 0x05000000;
    public static final int MATCH_CATEGORY_TYPE = 0x06000000;
    public static final int NO_MATCH_TYPE = -1;
    public static final int NO_MATCH_DATA = -2;
    public static final int NO_MATCH_ACTION = -3;
    public static final int NO_MATCH_CATEGORY = -4;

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

    public final int countDataTypes() {
        return dataTypes.size();
    }

    public final String getDataType(int index) {
        return dataTypes.get(index);
    }

    // Android hidden API：Tinker InlineFenceAction 等框架代码会直接调用这些
    // 计数方法判断 IntentFilter 形态；当前 runtime 未建模的维度返回 0。
    public final int countDataSchemeSpecificParts() {
        return 0;
    }

    public final int countDataAuthorities() {
        return 0;
    }

    public final int countDataPaths() {
        return 0;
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

    public final int matchAction(String action) {
        if (actions.isEmpty()) return MATCH_CATEGORY_EMPTY + MATCH_ADJUSTMENT_NORMAL;
        return actions.contains(action) ? MATCH_CATEGORY_EMPTY + MATCH_ADJUSTMENT_NORMAL : NO_MATCH_ACTION;
    }

    public final boolean matchCategories(Set<String> categories) {
        if (categories == null) return true;
        for (String category : categories) {
            if (category == null) continue;
            if (!this.categories.contains(category)) return false;
        }
        return true;
    }

    private static boolean matchType(String filterType, String type) {
        if (filterType == null || type == null) return false;
        if (filterType.equals(type)) return true;
        int slash = filterType.indexOf('/');
        if (slash < 0) return false;
        String filterBase = filterType.substring(0, slash);
        String filterSub = filterType.substring(slash + 1);
        int typeSlash = type.indexOf('/');
        if (typeSlash < 0) return false;
        String base = type.substring(0, typeSlash);
        String sub = type.substring(typeSlash + 1);
        if (!"*".equals(filterBase) && !filterBase.equalsIgnoreCase(base)) return false;
        return "*".equals(filterSub) || filterSub.equalsIgnoreCase(sub);
    }

    public final int matchData(String type, String scheme, Uri data) {
        final boolean hasSchemes = !dataSchemes.isEmpty();
        final boolean hasTypes = !dataTypes.isEmpty();
        if (!hasSchemes && !hasTypes) {
            return (type == null && data == null)
                    ? (MATCH_CATEGORY_EMPTY + MATCH_ADJUSTMENT_NORMAL) : NO_MATCH_DATA;
        }
        int match = MATCH_CATEGORY_EMPTY;
        if (hasSchemes) {
            if (scheme == null || !dataSchemes.contains(scheme)) return NO_MATCH_DATA;
            match = MATCH_CATEGORY_SCHEME;
        } else {
            if (scheme != null && !"".equals(scheme)
                    && !"content".equals(scheme) && !"file".equals(scheme)) {
                return NO_MATCH_DATA;
            }
        }
        if (hasTypes) {
            boolean typeMatched = false;
            if (type != null) {
                for (String filterType : dataTypes) {
                    if (matchType(filterType, type)) {
                        typeMatched = true;
                        break;
                    }
                }
            }
            if (!typeMatched) return NO_MATCH_TYPE;
            match = MATCH_CATEGORY_TYPE;
        } else if (type != null) {
            return NO_MATCH_TYPE;
        }
        return match + MATCH_ADJUSTMENT_NORMAL;
    }

    public final int match(String action, String type, String scheme, Uri data,
                           Set<String> categories) {
        return match(action, type, scheme, data, categories, null);
    }

    public final int match(String action, String type, String scheme, Uri data,
                           Set<String> categories, String logTag) {
        if (action != null && !actions.isEmpty() && !actions.contains(action)) {
            return NO_MATCH_ACTION;
        }
        int dataMatch = matchData(type, scheme, data);
        if (dataMatch < 0) return dataMatch;
        if (categories != null && !matchCategories(categories)) {
            return NO_MATCH_CATEGORY;
        }
        return dataMatch;
    }

    public final void writeToParcel(Parcel dest, int flags) {
        if (dest == null) return;
        dest.writeInt(actions.size());
        for (int i = 0; i < actions.size(); i++) dest.writeString(actions.get(i));
        dest.writeInt(categories.size());
        for (int i = 0; i < categories.size(); i++) dest.writeString(categories.get(i));
        dest.writeInt(dataSchemes.size());
        for (int i = 0; i < dataSchemes.size(); i++) dest.writeString(dataSchemes.get(i));
        dest.writeInt(dataTypes.size());
        for (int i = 0; i < dataTypes.size(); i++) dest.writeString(dataTypes.get(i));
        dest.writeInt(0); // scheme specific parts
        dest.writeInt(0); // authorities
        dest.writeInt(0); // paths
        dest.writeInt(priority);
    }
}
