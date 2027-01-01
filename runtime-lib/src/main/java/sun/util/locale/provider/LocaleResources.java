package sun.util.locale.provider;

import java.text.DateFormatSymbols;
import java.util.Collections;
import java.util.Enumeration;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;
import java.util.ResourceBundle;

public class LocaleResources {
    private final Locale locale;
    public LocaleResources(Locale locale) { this.locale = locale; }

    public String[] getNumberPatterns() {
        return new String[] { "#,##0.###", "\u00a4#,##0.00", "0%", "#E0" };
    }

    public ResourceBundle getJavaTimeFormatData() {
        return new MapBundle(Collections.<String, Object>emptyMap());
    }

    public ResourceBundle getDateFormatData() {
        return dateFormatBundle(locale);
    }

    static ResourceBundle dateFormatBundle(Locale l) {
        DateFormatSymbols dfs = new DateFormatSymbols(l == null ? Locale.getDefault() : l);
        Map<String, Object> m = new LinkedHashMap<>();
        m.put("Eras", dfs.getEras());
        m.put("MonthNames", dfs.getMonths());
        m.put("MonthAbbreviations", dfs.getShortMonths());
        m.put("AmPmMarkers", dfs.getAmPmStrings());
        m.put("DateTimePatternChars", dfs.getLocalPatternChars());
        String[] wd = dfs.getWeekdays();
        String[] sw = dfs.getShortWeekdays();
        String[] dayNames = new String[wd.length - 1];
        String[] dayAbbr = new String[sw.length - 1];
        for (int i = 1; i < wd.length; i++) {
            dayNames[i - 1] = wd[i];
            dayAbbr[i - 1] = sw[i];
        }
        m.put("DayNames", dayNames);
        m.put("DayAbbreviations", dayAbbr);
        return new MapBundle(m);
    }

    private static final class MapBundle extends ResourceBundle {
        private final Map<String, Object> map;
        MapBundle(Map<String, Object> map) { this.map = map; }
        @Override protected Object handleGetObject(String key) { return map.get(key); }
        @Override public Enumeration<String> getKeys() { return Collections.enumeration(map.keySet()); }
        @Override public boolean containsKey(String key) { return map.containsKey(key); }
    }
}
