package android.content.pm;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;

import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Guest-side ShortcutManager: records dynamic shortcuts requested by the app
 * into guest SharedPreferences so the host desktop can show them in the
 * launcher long-press menu.
 */
public class ShortcutManager {
    static final String PREFS_NAME = "nestvm_shortcuts";
    static final String KEY_DYNAMIC = "dynamic_v1";

    private static SharedPreferences sFallbackPrefs;
    private final Context mContext;

    public ShortcutManager() {
        mContext = null;
    }

    public ShortcutManager(Context context) {
        mContext = context;
    }

    private SharedPreferences prefs() {
        if (mContext != null) {
            try {
                return mContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
            } catch (Throwable ignored) {
            }
        }
        return sFallbackPrefs;
    }

    public boolean isRateLimitingActive() { return false; }
    public int getMaxShortcutCountPerActivity() { return 5; }
    public int getRemainingCallCount() { return 10; }

    public List<ShortcutInfo> getDynamicShortcuts() {
        return decode(loadRaw());
    }

    public List<ShortcutInfo> getManifestShortcuts() {
        return Collections.emptyList();
    }

    public List<ShortcutInfo> getPinnedShortcuts() {
        return Collections.emptyList();
    }

    public List<ShortcutInfo> getShortcuts(int types) {
        List<ShortcutInfo> dynamic = getDynamicShortcuts();
        return dynamic == null ? new ArrayList<ShortcutInfo>() : dynamic;
    }

    public boolean setDynamicShortcuts(List<ShortcutInfo> shortcutInfoList) {
        saveRaw(encode(shortcutInfoList));
        return true;
    }

    public boolean addDynamicShortcuts(List<ShortcutInfo> shortcutInfoList) {
        List<ShortcutInfo> merged = getDynamicShortcuts();
        Map<String, ShortcutInfo> byId = new LinkedHashMap<String, ShortcutInfo>();
        for (int i = 0; i < merged.size(); i++) {
            ShortcutInfo info = merged.get(i);
            if (info != null && info.getId() != null) byId.put(info.getId(), info);
        }
        if (shortcutInfoList != null) {
            for (int i = 0; i < shortcutInfoList.size(); i++) {
                ShortcutInfo info = shortcutInfoList.get(i);
                if (info != null && info.getId() != null) byId.put(info.getId(), info);
            }
        }
        saveRaw(encode(new ArrayList<ShortcutInfo>(byId.values())));
        return true;
    }

    public void removeDynamicShortcuts(List<String> shortcutIds) {
        List<ShortcutInfo> list = getDynamicShortcuts();
        if (shortcutIds == null || shortcutIds.isEmpty()) return;
        List<ShortcutInfo> kept = new ArrayList<ShortcutInfo>();
        for (int i = 0; i < list.size(); i++) {
            ShortcutInfo info = list.get(i);
            if (info != null && !shortcutIds.contains(info.getId())) kept.add(info);
        }
        saveRaw(encode(kept));
    }

    public void removeAllDynamicShortcuts() {
        saveRaw("");
    }

    public void updateShortcuts(List<ShortcutInfo> shortcutInfoList) {
        addDynamicShortcuts(shortcutInfoList);
    }

    public void removeLongLivedShortcuts(List<String> shortcutIds) {
        removeDynamicShortcuts(shortcutIds);
    }

    public void reportShortcutUsed(String shortcutId) {}

    public boolean isRequestPinShortcutSupported() { return false; }

    public void enableShortcuts(List<String> shortcutIds) {}
    public void disableShortcuts(List<String> shortcutIds) {}
    public void disableShortcuts(List<String> shortcutIds, int disabledMessageResId) {}
    public void disableShortcuts(List<String> shortcutIds, CharSequence disabledMessage) {}

    private String loadRaw() {
        SharedPreferences p = prefs();
        if (p == null) return "";
        try {
            String value = p.getString(KEY_DYNAMIC, "");
            return value == null ? "" : value;
        } catch (Throwable ignored) {
            return "";
        }
    }

    private void saveRaw(String raw) {
        SharedPreferences p = prefs();
        if (p == null) return;
        try {
            p.edit().putString(KEY_DYNAMIC, raw == null ? "" : raw).commit();
        } catch (Throwable ignored) {
        }
    }

    private static String clean(String value) {
        if (value == null) return "";
        return value.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ');
    }

    private static String encode(List<ShortcutInfo> list) {
        if (list == null || list.isEmpty()) return "";
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < list.size(); i++) {
            ShortcutInfo info = list.get(i);
            if (info == null || info.getId() == null || info.getId().length() == 0) continue;
            Intent intent = info.getIntent();
            String action = intent == null ? "" : clean(intent.getAction());
            String data = intent == null ? "" : clean(intent.getDataString());
            String pkg = "";
            String cls = "";
            if (intent != null) {
                pkg = clean(intent.getComponentPackage());
                cls = clean(intent.getComponentClassName());
                if (pkg.length() == 0 && intent.getPackage() != null) {
                    pkg = clean(intent.getPackage());
                }
            }
            if (pkg.length() == 0 && info.mPackageName != null) pkg = clean(info.mPackageName);
            if (out.length() > 0) out.append('\n');
            out.append(clean(info.getId())).append('\t')
                    .append(clean(info.getShortLabel() == null ? "" : info.getShortLabel().toString())).append('\t')
                    .append(clean(info.getLongLabel() == null ? "" : info.getLongLabel().toString())).append('\t')
                    .append(action).append('\t')
                    .append(data).append('\t')
                    .append(pkg).append('\t')
                    .append(cls);
        }
        return out.toString();
    }

    private List<ShortcutInfo> decode(String raw) {
        List<ShortcutInfo> list = new ArrayList<ShortcutInfo>();
        if (raw == null || raw.length() == 0) return list;
        String[] lines = raw.split("\n");
        for (int i = 0; i < lines.length; i++) {
            if (lines[i].length() == 0) continue;
            String[] f = lines[i].split("\t", -1);
            if (f.length < 7 || f[0].length() == 0) continue;
            ShortcutInfo info = new ShortcutInfo();
            info.mId = f[0];
            info.mShortLabel = f[1];
            info.mLongLabel = f[2];
            info.mPackageName = f[5];
            Intent intent = new Intent();
            if (f[3].length() > 0) intent.setAction(f[3]);
            if (f[4].length() > 0) intent.setData(android.net.Uri.parse(f[4]));
            if (f[6].length() > 0) {
                intent.setComponent(new ComponentName(f[5], f[6]));
            } else if (f[5].length() > 0) {
                intent.setPackage(f[5]);
            }
            info.mIntent = intent;
            list.add(info);
        }
        return list;
    }
}
