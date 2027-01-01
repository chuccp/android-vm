package java.util;

public class TimeZone {
    private static volatile TimeZone defaultZone;
    private static volatile String systemZoneId;

    private String id;
    private int rawOffset;
    private boolean systemZone;

    public TimeZone(String id) {
        this.id = canonicalId(id);
        this.rawOffset = rawOffsetFor(this.id);
    }

    private static String resolveSystemZoneId() {
        String cached = systemZoneId;
        if (cached != null) return cached;
        String value = "";
        try {
            value = android.content.VmContext.getSystemProperty(
                    "persist.sys.timezone", "");
        } catch (Throwable ignored) {
        }
        if (value == null || value.isEmpty()) value = "GMT";
        cached = canonicalId(value);
        systemZoneId = cached;
        return cached;
    }

    private static TimeZone createSystemDefault() {
        String id = resolveSystemZoneId();
        TimeZone zone = new TimeZone(id);
        zone.systemZone = true;
        try {
            zone.rawOffset = android.content.VmContext.timeZoneOffset(
                    System.currentTimeMillis());
        } catch (Throwable ignored) {
        }
        return zone;
    }

    public static TimeZone getDefault() {
        TimeZone zone = defaultZone;
        if (zone == null) {
            synchronized (TimeZone.class) {
                zone = defaultZone;
                if (zone == null) {
                    zone = createSystemDefault();
                    defaultZone = zone;
                }
            }
        }
        return zone;
    }

    public static void setDefault(TimeZone zone) {
        if (zone == null) throw new NullPointerException("zone");
        defaultZone = zone;
    }

    public static TimeZone getTimeZone(String id) {
        return new TimeZone(id);
    }

    public String getID() {
        return id;
    }

    public void setID(String id) {
        this.id = canonicalId(id);
    }

    public int getRawOffset() {
        return rawOffset;
    }

    public void setRawOffset(int offset) {
        rawOffset = offset;
    }

    public int getDSTSavings() {
        return 0;
    }

    public int getOffset(long date) {
        if (systemZone) {
            try {
                return android.content.VmContext.timeZoneOffset(date);
            } catch (Throwable ignored) {
            }
        }
        return rawOffset;
    }

    public boolean useDaylightTime() {
        return false;
    }

    public boolean inDaylightTime(Date date) {
        return false;
    }

    public String getDisplayName() {
        return id;
    }

    public static String[] getAvailableIDs() {
        return new String[] { "GMT", "UTC", "Asia/Shanghai", "Asia/Tokyo",
                              "America/New_York", "Europe/London" };
    }

    public final String getDisplayName(int style, Locale locale) {
        return id;
    }

    @Override
    public Object clone() {
        TimeZone copy = new TimeZone(id);
        copy.rawOffset = rawOffset;
        copy.systemZone = systemZone;
        return copy;
    }

    private static String canonicalId(String value) {
        return value == null || value.isEmpty() ||
            "UTC".equals(value) || "Etc/UTC".equals(value) ||
            "Etc/GMT".equals(value) ? "GMT" : value;
    }

    private static int rawOffsetFor(String id) {
        if (id != null && (id.startsWith("GMT+") || id.startsWith("UTC+"))) {
            int mins = parseGmtOffsetMinutes(id.substring(4));
            if (mins != Integer.MIN_VALUE) return mins * 60 * 1000;
        }
        if (id != null && (id.startsWith("GMT-") || id.startsWith("UTC-"))) {
            int mins = parseGmtOffsetMinutes(id.substring(4));
            if (mins != Integer.MIN_VALUE) return -mins * 60 * 1000;
        }
        if ("Asia/Shanghai".equals(id) ||
                "Asia/Chongqing".equals(id) ||
                "Asia/Harbin".equals(id)) {
            return 8 * 60 * 60 * 1000;
        }
        if ("Asia/Tokyo".equals(id) || "Asia/Seoul".equals(id)) {
            return 9 * 60 * 60 * 1000;
        }
        if ("America/New_York".equals(id) ||
                "America/Toronto".equals(id)) {
            return -5 * 60 * 60 * 1000;
        }
        if ("America/Los_Angeles".equals(id)) {
            return -8 * 60 * 60 * 1000;
        }
        return 0;
    }

    private static int parseGmtOffsetMinutes(String spec) {
        if (spec == null || spec.isEmpty()) return Integer.MIN_VALUE;
        try {
            int colon = spec.indexOf(':');
            if (colon >= 0) {
                int hours = Integer.parseInt(spec.substring(0, colon));
                int minutes = Integer.parseInt(spec.substring(colon + 1));
                return hours * 60 + minutes;
            }
            return Integer.parseInt(spec) * 60;
        } catch (NumberFormatException ignored) {
            return Integer.MIN_VALUE;
        }
    }

    // ---- overlay：ctor/SHORT/LONG/NO_TIMEZONE/getOffsets/toZoneId API 补全 ----
    public static final int SHORT = 3;
    public static final int LONG = 4;

    public static final TimeZone NO_TIMEZONE = null;

    protected TimeZone() {
        this.id = "GMT";
    }

    public TimeZone(String id, int rawOffset) {
        this.id = id;
        this.rawOffset = rawOffset;
    }

    int getOffsets(long time, int[] offsets) {
        int raw = getRawOffset();
        int dst = getOffset(time) - raw;
        if (offsets != null) {
            offsets[0] = raw;
            offsets[1] = dst;
        }
        return raw + dst;
    }

    public int getOffsets(int era, int year, int month, int day,
                          int dayOfWeek, int milliseconds, int[] offsets) {
        return getOffsets(0L, offsets);
    }

    public String getDisplayName(boolean daylight, int style) {
        return getDisplayName();
    }

    public String getDisplayName(boolean daylight, int style, Locale locale) {
        return getDisplayName();
    }

    public String getDisplayName(Locale locale) {
        return getDisplayName();
    }

    public java.time.ZoneId toZoneId() {
        return java.time.ZoneId.of(getID());
    }
}
