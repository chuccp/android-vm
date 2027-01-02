package android.graphics.fonts;

import android.graphics.VmHostFonts;

import java.io.File;
import java.util.HashSet;
import java.util.Set;

/** android.graphics.fonts.SystemFonts（AOSP 系统字体表）。 */
public final class SystemFonts {
    private SystemFonts() {
    }

    public static Set<Font> getAvailableFonts() {
        HashSet<Font> result = new HashSet<>();
        if (!VmHostFonts.available()) return result;
        String table = VmHostFonts.systemFontTable();
        if (table == null || table.isEmpty()) return result;
        int lineStart = 0;
        final int length = table.length();
        while (lineStart < length) {
            int lineEnd = table.indexOf('\n', lineStart);
            if (lineEnd < 0) lineEnd = length;
            String line = table.substring(lineStart, lineEnd);
            lineStart = lineEnd + 1;
            if (line.isEmpty()) continue;
            String[] fields = splitFields(line);
            if (fields.length < 5 || fields[0].isEmpty()) continue;
            int weight = 400;
            int slant = 0;
            int ttcIndex = 0;
            try {
                weight = Integer.parseInt(fields[1]);
                slant = Integer.parseInt(fields[2]);
                ttcIndex = Integer.parseInt(fields[3]);
            } catch (NumberFormatException ignored) {
            }
            FontVariationAxis[] axes = fields[4].isEmpty()
                    ? new FontVariationAxis[0]
                    : FontVariationAxis.fromFontVariationSettings(fields[4]);
            if (axes == null) axes = new FontVariationAxis[0];
            result.add(Font.createSystemFont(fields[0], weight, slant, ttcIndex, axes));
        }
        return result;
    }

    /** 供 Typeface/字体回退链按绝对路径获取系统字体对象。 */
    public static Font getSystemFont(File file) {
        if (file == null) return null;
        String path = file.getAbsolutePath();
        for (Font font : getAvailableFonts()) {
            File current = font.getFile();
            if (current != null && path.equals(current.getAbsolutePath())) {
                return font;
            }
        }
        return null;
    }

    private static String[] splitFields(String line) {
        java.util.ArrayList<String> fields = new java.util.ArrayList<>();
        int start = 0;
        for (int i = 0; i < line.length(); i++) {
            if (line.charAt(i) == '\u001f') {
                fields.add(line.substring(start, i));
                start = i + 1;
            }
        }
        fields.add(line.substring(start));
        return fields.toArray(new String[0]);
    }
}
