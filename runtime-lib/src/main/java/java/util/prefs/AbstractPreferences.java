package java.util.prefs;

import java.io.OutputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

public abstract class AbstractPreferences extends Preferences {
    private final AbstractPreferences parent;
    private final String name;
    protected final Object lock = new Object();
    protected boolean newNode = false;
    private final Map<String, String> values = new HashMap<>();
    private final Map<String, AbstractPreferences> children = new HashMap<>();
    private final List<PreferenceChangeListener> preferenceListeners = new ArrayList<>();
    private final List<NodeChangeListener> nodeListeners = new ArrayList<>();

    protected AbstractPreferences(AbstractPreferences parent, String name) {
        this.parent = parent;
        this.name = name;
    }

    protected abstract String getSpi(String key);
    protected abstract void putSpi(String key, String value);
    protected abstract void removeSpi(String key);
    protected abstract void removeNodeSpi() throws BackingStoreException;
    protected abstract String[] keysSpi() throws BackingStoreException;
    protected abstract String[] childrenNamesSpi() throws BackingStoreException;
    protected abstract AbstractPreferences childSpi(String name);
    protected abstract void syncSpi() throws BackingStoreException;
    protected abstract void flushSpi() throws BackingStoreException;

    public void put(String key, String value) {
        if (key == null || value == null) throw new NullPointerException();
        synchronized (lock) {
            putSpi(key, value);
            values.put(key, value);
        }
        for (PreferenceChangeListener listener : new ArrayList<>(preferenceListeners)) {
            listener.preferenceChange(new PreferenceChangeEvent(this, key, value));
        }
    }

    public String get(String key, String def) {
        if (key == null) throw new NullPointerException();
        synchronized (lock) {
            String value = getSpi(key);
            return value != null ? value : def;
        }
    }

    public void remove(String key) {
        if (key == null) throw new NullPointerException();
        synchronized (lock) {
            removeSpi(key);
            values.remove(key);
        }
    }

    public void clear() throws BackingStoreException {
        synchronized (lock) {
            for (String key : keysSpi()) removeSpi(key);
            values.clear();
        }
    }

    public void putInt(String key, int value) { put(key, Integer.toString(value)); }
    public int getInt(String key, int def) {
        try { return Integer.parseInt(get(key, null)); } catch (Exception e) { return def; }
    }
    public void putLong(String key, long value) { put(key, Long.toString(value)); }
    public long getLong(String key, long def) {
        try { return Long.parseLong(get(key, null)); } catch (Exception e) { return def; }
    }
    public void putBoolean(String key, boolean value) { put(key, Boolean.toString(value)); }
    public boolean getBoolean(String key, boolean def) {
        String value = get(key, null);
        if (value == null) return def;
        if ("true".equalsIgnoreCase(value)) return true;
        if ("false".equalsIgnoreCase(value)) return false;
        return def;
    }
    public void putFloat(String key, float value) { put(key, Float.toString(value)); }
    public float getFloat(String key, float def) {
        try { return Float.parseFloat(get(key, null)); } catch (Exception e) { return def; }
    }
    public void putDouble(String key, double value) { put(key, Double.toString(value)); }
    public double getDouble(String key, double def) {
        try { return Double.parseDouble(get(key, null)); } catch (Exception e) { return def; }
    }
    public void putByteArray(String key, byte[] value) {
        put(key, byteArrayToString(value));
    }
    public byte[] getByteArray(String key, byte[] def) {
        String value = get(key, null);
        if (value == null) return def;
        try { return stringToByteArray(value); } catch (Exception e) { return def; }
    }
    private static String byteArrayToString(byte[] value) {
        if (value == null) return null;
        char[] chars = new char[value.length];
        for (int i = 0; i < value.length; i++) chars[i] = (char) (value[i] & 0xff);
        return new String(chars);
    }
    private static byte[] stringToByteArray(String value) {
        byte[] result = new byte[value.length()];
        for (int i = 0; i < value.length(); i++) result[i] = (byte) value.charAt(i);
        return result;
    }

    public String[] keys() throws BackingStoreException {
        synchronized (lock) {
            return keysSpi();
        }
    }

    public String[] childrenNames() throws BackingStoreException {
        synchronized (lock) {
            return childrenNamesSpi();
        }
    }

    protected final AbstractPreferences[] cachedChildren() {
        synchronized (lock) {
            return children.values().toArray(new AbstractPreferences[0]);
        }
    }

    public Preferences parent() { return parent; }
    public String name() { return name; }

    public String absolutePath() {
        if (parent == null) return "/";
        String parentPath = parent.absolutePath();
        return parentPath.equals("/") ? "/" + name : parentPath + "/" + name;
    }

    public boolean isUserNode() {
        AbstractPreferences root = this;
        while (root.parent != null) root = root.parent;
        return root == Preferences.userRoot();
    }

    public Preferences node(String pathName) {
        if (pathName == null) throw new NullPointerException();
        if (pathName.isEmpty()) throw new IllegalArgumentException("empty path");
        AbstractPreferences node = this;
        if (pathName.startsWith("/")) {
            node = this;
            while (node.parent != null) node = node.parent;
            pathName = pathName.substring(1);
        }
        for (String part : pathName.split("/")) {
            if (part.isEmpty()) continue;
            if (part.equals(".")) continue;
            if (part.equals("..")) {
                node = node.parent != null ? node.parent : node;
                continue;
            }
            AbstractPreferences child;
            synchronized (node.lock) {
                child = (AbstractPreferences) node.children.get(part);
                if (child == null) {
                    child = node.childSpi(part);
                    if (child == null) {
                        child = new MemoryPreferences(node, part);
                    }
                    node.children.put(part, child);
                }
            }
            node = child;
        }
        return node;
    }

    public boolean nodeExists(String pathName) throws BackingStoreException {
        if (pathName == null) throw new NullPointerException();
        if (pathName.isEmpty()) return false;
        try {
            return node(pathName) != null;
        } catch (IllegalArgumentException e) {
            return false;
        }
    }

    public void removeNode() throws BackingStoreException {
        if (parent == null) throw new BackingStoreException("Cannot remove root");
        synchronized (parent.lock) {
            parent.children.remove(name);
        }
        removeNodeSpi();
    }

    public void flush() throws BackingStoreException {
        synchronized (lock) { flushSpi(); }
    }

    public void sync() throws BackingStoreException {
        synchronized (lock) { syncSpi(); }
    }

    public void addPreferenceChangeListener(PreferenceChangeListener pcl) {
        if (pcl != null) preferenceListeners.add(pcl);
    }
    public void removePreferenceChangeListener(PreferenceChangeListener pcl) {
        preferenceListeners.remove(pcl);
    }
    public void addNodeChangeListener(NodeChangeListener ncl) {
        if (ncl != null) nodeListeners.add(ncl);
    }
    public void removeNodeChangeListener(NodeChangeListener ncl) {
        nodeListeners.remove(ncl);
    }
    public void exportNode(OutputStream os) throws java.io.IOException, BackingStoreException {
    }
    public void exportSubtree(OutputStream os) throws java.io.IOException, BackingStoreException {
    }

    @Override
    public String toString() {
        return (isUserNode() ? "User" : "System") + " preferences node at " + absolutePath();
    }
}
