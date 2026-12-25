package com.nestvm.host.catalog;

import android.content.Context;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Reads dynamic shortcuts recorded by guest ShortcutManager from the guest
 * SharedPreferences store (apps/<package>/shared_prefs/nestvm_shortcuts.xml).
 */
public final class AppShortcutStore {
    private static final String PREFS_FILE = "nestvm_shortcuts.xml";
    private static final String KEY_DYNAMIC = "dynamic_v1";

    private AppShortcutStore() {}

    public static List<AppShortcut> load(Context context, ApkEntry app) {
        List<AppShortcut> result = new ArrayList<>();
        if (context == null || app == null || app.packageName == null
                || app.packageName.isEmpty()) {
            return result;
        }
        File file = new File(new File(new File(context.getFilesDir(), "apps"),
                app.packageName), "shared_prefs/" + PREFS_FILE);
        if (!file.isFile()) return result;
        String raw = null;
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                new FileInputStream(file), StandardCharsets.US_ASCII))) {
            String line;
            while ((line = reader.readLine()) != null) {
                if (line.startsWith("s\t")) {
                    String[] parts = line.split("\t", 3);
                    if (parts.length == 3 && KEY_DYNAMIC.equals(decodeHex(parts[1]))) {
                        raw = decodeHex(parts[2]);
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        if (raw == null || raw.isEmpty()) return result;
        Map<String, AppShortcut> byId = new LinkedHashMap<>();
        String[] lines = raw.split("\n");
        for (String line : lines) {
            if (line.isEmpty()) continue;
            String[] f = line.split("\t", -1);
            if (f.length < 7 || f[0].isEmpty()) continue;
            String label = !f[1].isEmpty() ? f[1] : f[2];
            if (label.isEmpty()) label = f[0];
            AppShortcut shortcut = new AppShortcut(f[0], label, f[3], f[4], f[5], f[6]);
            byId.put(shortcut.id, shortcut);
        }
        result.addAll(byId.values());
        return result;
    }

    /** Guest SharedPreferences stores each UTF-16 code unit as four hex digits. */
    private static String decodeHex(String value) {
        if (value == null || value.isEmpty()) return "";
        int len = value.length();
        StringBuilder out = new StringBuilder((len + 3) / 4);
        for (int i = 0; i + 3 < len; i += 4) {
            int code = 0;
            for (int j = 0; j < 4; j++) {
                int digit = Character.digit(value.charAt(i + j), 16);
                if (digit < 0) return "";
                code = (code << 4) | digit;
            }
            out.append((char) code);
        }
        return out.toString();
    }
}
