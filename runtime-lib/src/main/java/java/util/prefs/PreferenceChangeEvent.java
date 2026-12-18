package java.util.prefs;

import java.util.EventObject;

public class PreferenceChangeEvent extends EventObject {
    private final Preferences node;
    private final String key;
    private final String newValue;

    public PreferenceChangeEvent(Preferences node, String key, String newValue) {
        super(node);
        this.node = node;
        this.key = key;
        this.newValue = newValue;
    }
    public Preferences getNode() { return node; }
    public String getKey() { return key; }
    public String getNewValue() { return newValue; }
}
