package java.util;

/** Guest 侧 java.util.SimpleTimeZone（lib owner，最小面）。 */
public class SimpleTimeZone extends TimeZone {

    private static final long serialVersionUID = -403250971215465050L;

    private int mRawOffset;
    private boolean mUseDaylightTime;

    public SimpleTimeZone(int rawOffset, String ID) {
        mRawOffset = rawOffset;
        if (ID != null) setID(ID);
    }

    public SimpleTimeZone(int rawOffset, String ID, int startMonth, int startDay,
                          int startDayOfWeek, int startTime, int endMonth, int endDay,
                          int endDayOfWeek, int endTime) {
        this(rawOffset, ID);
        mUseDaylightTime = true;
    }

    @Override
    public int getRawOffset() {
        return mRawOffset;
    }

    @Override
    public void setRawOffset(int offsetMillis) {
        mRawOffset = offsetMillis;
    }

    @Override
    public boolean inDaylightTime(Date date) {
        return false;
    }

    @Override
    public boolean useDaylightTime() {
        return mUseDaylightTime;
    }
}
