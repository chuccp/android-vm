package java.util.prefs;

import java.util.HashMap;
import java.util.Map;

final class MemoryPreferences extends AbstractPreferences {
    private final Map<String, String> values = new HashMap<>();

    MemoryPreferences(AbstractPreferences parent, String name) {
        super(parent, name);
        newNode = true;
    }

    @Override protected String getSpi(String key) { return values.get(key); }
    @Override protected void putSpi(String key, String value) { values.put(key, value); }
    @Override protected void removeSpi(String key) { values.remove(key); }
    @Override protected void removeNodeSpi() { values.clear(); }
    @Override protected String[] keysSpi() { return values.keySet().toArray(new String[0]); }
    @Override protected String[] childrenNamesSpi() { return new String[0]; }
    @Override protected AbstractPreferences childSpi(String name) { return null; }
    @Override protected void syncSpi() { }
    @Override protected void flushSpi() { }
}
