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

    /**
     * 按 ID 返回时区。
     *
     * <p>此前无论传什么 ID 都返回 0 偏移，TextClock 显式
     * {@code setTimeZone("Asia/Shanghai")} 也按 GMT 格式化：同一台机器同一时刻
     * 直装显示 09:44、桥接显示 01:44（差 8 小时）。guest 没有 tzdata，这里按
     * 常见 ID 给固定原始偏移（不实现夏令时）。
     */
    public static TimeZone getTimeZone(String id) {
        final String zoneId = id == null ? "GMT" : id;
        return new SimpleTimeZone(rawOffsetFor(zoneId), zoneId);
    }

    /** 常见时区的原始偏移（毫秒）；未知 ID 回落 GMT。 */
    private static int rawOffsetFor(String id) {
        final int hour = 3600 * 1000;
        if (id.equals("UTC") || id.equals("GMT") || id.equals("Etc/UTC")
                || id.equals("Etc/GMT") || id.equals("Zulu")) {
            return 0;
        }
        if (id.equals("Asia/Shanghai") || id.equals("Asia/Chongqing")
                || id.equals("Asia/Hong_Kong") || id.equals("Asia/Macau")
                || id.equals("Asia/Taipei") || id.equals("Asia/Singapore")
                || id.equals("Asia/Kuala_Lumpur") || id.equals("Asia/Manila")
                || id.equals("Australia/Perth") || id.equals("PRC")) {
            return 8 * hour;
        }
        if (id.equals("Asia/Tokyo") || id.equals("Asia/Seoul")
                || id.equals("Asia/Pyongyang")) {
            return 9 * hour;
        }
        if (id.equals("Asia/Bangkok") || id.equals("Asia/Jakarta")
                || id.equals("Asia/Ho_Chi_Minh")) {
            return 7 * hour;
        }
        if (id.equals("Asia/Kolkata") || id.equals("Asia/Calcutta")) {
            return 5 * hour + 1800 * 1000;
        }
        if (id.equals("Asia/Dubai")) return 4 * hour;
        if (id.equals("Europe/Moscow")) return 3 * hour;
        if (id.equals("Europe/Berlin") || id.equals("Europe/Paris")
                || id.equals("Europe/Rome") || id.equals("Europe/Madrid")
                || id.equals("Europe/Amsterdam") || id.equals("Europe/Brussels")
                || id.equals("Europe/Vienna") || id.equals("Europe/Zurich")
                || id.equals("Europe/Stockholm") || id.equals("Europe/Warsaw")
                || id.equals("CET")) {
            return 1 * hour;
        }
        if (id.equals("Europe/London") || id.equals("Europe/Dublin")
                || id.equals("Europe/Lisbon") || id.equals("WET")) {
            return 0;
        }
        if (id.equals("America/New_York") || id.equals("America/Toronto")
                || id.equals("America/Detroit") || id.equals("US/Eastern")
                || id.equals("EST")) {
            return -5 * hour;
        }
        if (id.equals("America/Chicago") || id.equals("America/Winnipeg")
                || id.equals("US/Central") || id.equals("CST")) {
            return -6 * hour;
        }
        if (id.equals("America/Denver") || id.equals("America/Edmonton")
                || id.equals("US/Mountain") || id.equals("MST")) {
            return -7 * hour;
        }
        if (id.equals("America/Los_Angeles") || id.equals("America/Vancouver")
                || id.equals("US/Pacific") || id.equals("PST")) {
            return -8 * hour;
        }
        if (id.equals("America/Sao_Paulo")) return -3 * hour;
        if (id.equals("Australia/Sydney") || id.equals("Australia/Melbourne")
                || id.equals("Australia/Brisbane")) {
            return 10 * hour;
        }
        if (id.equals("Pacific/Auckland")) return 12 * hour;
        return 0;
    }

    public static String[] getAvailableIDs() {
        return new String[] {
            "GMT", "UTC", "Asia/Shanghai", "Asia/Tokyo", "Asia/Hong_Kong",
            "Asia/Singapore", "Europe/London", "Europe/Berlin", "Europe/Moscow",
            "America/New_York", "America/Chicago", "America/Denver",
            "America/Los_Angeles", "Australia/Sydney", "Pacific/Auckland",
        };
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
