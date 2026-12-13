package java.util;

/**
 * Guest 侧 java.util.TimeZone（lib owner）。
 *
 * <p>时区状态面：默认时区、ID、显示名与原始偏移。TextClock 等控件与直跑线
 * 夹具会直接使用它；缺类会让类型解析直接失败。
 */
public abstract class TimeZone implements java.io.Serializable, Cloneable {

    private static final long serialVersionUID = 3581463369166924961L;

    public static final int SHORT = 0;
    public static final int LONG = 1;

    private static TimeZone sDefault;

    private String mID = "GMT";

    public TimeZone() {
    }

    public static synchronized TimeZone getDefault() {
        if (sDefault == null) sDefault = new SimpleTimeZone(0, "GMT");
        return sDefault;
    }

    public static synchronized void setDefault(TimeZone zone) {
        if (zone != null) sDefault = zone;
    }

    public static TimeZone getTimeZone(String id) {
        return new SimpleTimeZone(0, id == null ? "GMT" : id);
    }

    public static String[] getAvailableIDs() {
        return new String[] {"GMT", "UTC"};
    }

    public String getID() {
        return mID;
    }

    public void setID(String id) {
        if (id != null) mID = id;
    }

    public String getDisplayName() {
        return mID;
    }

    public String getDisplayName(boolean daylight, int style) {
        return mID;
    }

    public String getDisplayName(boolean daylight, int style, Locale locale) {
        return mID;
    }

    public int getOffset(long date) {
        return getRawOffset();
    }

    public abstract int getRawOffset();

    public abstract void setRawOffset(int offsetMillis);

    public abstract boolean inDaylightTime(java.util.Date date);

    public abstract boolean useDaylightTime();

    public boolean observesDaylightTime() {
        return useDaylightTime();
    }

    public boolean hasSameRules(TimeZone other) {
        return other != null && getRawOffset() == other.getRawOffset()
                && useDaylightTime() == other.useDaylightTime();
    }

    @Override
    public Object clone() {
        try {
            return super.clone();
        } catch (CloneNotSupportedException error) {
            return this;
        }
    }
}
