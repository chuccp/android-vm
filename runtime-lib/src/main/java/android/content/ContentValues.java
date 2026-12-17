package android.content;

import java.util.HashMap;
import java.util.Map;
import java.util.Set;

/**
 * AOSP ContentValues: typed key/value map used by SQLiteDatabase CRUD APIs.
 */
public final class ContentValues {
    private final HashMap<String, Object> mValues;

    public ContentValues() {
        mValues = new HashMap<>();
    }

    public ContentValues(int size) {
        mValues = new HashMap<>(size);
    }

    public ContentValues(ContentValues from) {
        mValues = from == null ? new HashMap<>() : new HashMap<>(from.mValues);
    }

    public boolean equals(Object object) {
        if (!(object instanceof ContentValues)) return false;
        return mValues.equals(((ContentValues) object).mValues);
    }

    public int hashCode() {
        return mValues.hashCode();
    }

    public void put(String key, String value) { mValues.put(key, value); }
    public void put(String key, Byte value) { mValues.put(key, value); }
    public void put(String key, Short value) { mValues.put(key, value); }
    public void put(String key, Integer value) { mValues.put(key, value); }
    public void put(String key, Long value) { mValues.put(key, value); }
    public void put(String key, Float value) { mValues.put(key, value); }
    public void put(String key, Double value) { mValues.put(key, value); }
    public void put(String key, Boolean value) { mValues.put(key, value); }
    public void put(String key, byte[] value) { mValues.put(key, value); }
    public void putNull(String key) { mValues.put(key, null); }
    public void putAll(ContentValues other) {
        if (other != null) mValues.putAll(other.mValues);
    }

    public int size() { return mValues.size(); }
    public void clear() { mValues.clear(); }
    public boolean containsKey(String key) { return mValues.containsKey(key); }
    public Object get(String key) { return mValues.get(key); }
    public void remove(String key) { mValues.remove(key); }
    public Set<String> keySet() { return mValues.keySet(); }
    public Set<Map.Entry<String, Object>> valueSet() { return mValues.entrySet(); }

    public String getAsString(String key) {
        Object value = mValues.get(key);
        return value != null ? value.toString() : null;
    }

    public Integer getAsInteger(String key) {
        Object value = mValues.get(key);
        if (value == null) return null;
        if (value instanceof Integer) return (Integer) value;
        try {
            if (value instanceof Number) return ((Number) value).intValue();
            return Integer.valueOf(value.toString());
        } catch (NumberFormatException e) {
            return null;
        }
    }

    public Long getAsLong(String key) {
        Object value = mValues.get(key);
        if (value == null) return null;
        if (value instanceof Long) return (Long) value;
        try {
            if (value instanceof Number) return ((Number) value).longValue();
            return Long.valueOf(value.toString());
        } catch (NumberFormatException e) {
            return null;
        }
    }

    public Short getAsShort(String key) {
        Object value = mValues.get(key);
        if (value == null) return null;
        try {
            if (value instanceof Number) return ((Number) value).shortValue();
            return Short.valueOf(value.toString());
        } catch (NumberFormatException e) {
            return null;
        }
    }

    public Byte getAsByte(String key) {
        Object value = mValues.get(key);
        if (value == null) return null;
        try {
            if (value instanceof Number) return ((Number) value).byteValue();
            return Byte.valueOf(value.toString());
        } catch (NumberFormatException e) {
            return null;
        }
    }

    public Double getAsDouble(String key) {
        Object value = mValues.get(key);
        if (value == null) return null;
        try {
            if (value instanceof Number) return ((Number) value).doubleValue();
            return Double.valueOf(value.toString());
        } catch (NumberFormatException e) {
            return null;
        }
    }

    public Float getAsFloat(String key) {
        Object value = mValues.get(key);
        if (value == null) return null;
        try {
            if (value instanceof Number) return ((Number) value).floatValue();
            return Float.valueOf(value.toString());
        } catch (NumberFormatException e) {
            return null;
        }
    }

    public Boolean getAsBoolean(String key) {
        Object value = mValues.get(key);
        if (value == null) return null;
        if (value instanceof Boolean) return (Boolean) value;
        if (value instanceof Number) return ((Number) value).intValue() != 0;
        String s = value.toString();
        if ("true".equalsIgnoreCase(s) || "1".equals(s)) return Boolean.TRUE;
        if ("false".equalsIgnoreCase(s) || "0".equals(s)) return Boolean.FALSE;
        return null;
    }

    public byte[] getAsByteArray(String key) {
        Object value = mValues.get(key);
        return value instanceof byte[] ? (byte[]) value : null;
    }

    @Override
    public String toString() {
        return mValues.toString();
    }
}