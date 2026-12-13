package java.util;

/**
 * Guest 侧 java.util.Date（lib owner）。
 *
 * <p>以毫秒时间戳为唯一状态；java.text 的格式化面按它计算字段。
 */
public class Date implements java.io.Serializable, Comparable<Date>, Cloneable {

    private static final long serialVersionUID = 1556950956123061458L;

    private long mMillis;

    public Date() {
        mMillis = System.currentTimeMillis();
    }

    public Date(long date) {
        mMillis = date;
    }

    public long getTime() {
        return mMillis;
    }

    public void setTime(long time) {
        mMillis = time;
    }

    public boolean before(Date when) {
        return when != null && mMillis < when.mMillis;
    }

    public boolean after(Date when) {
        return when != null && mMillis > when.mMillis;
    }

    @Override
    public int compareTo(Date another) {
        long other = another == null ? 0L : another.mMillis;
        return mMillis < other ? -1 : (mMillis > other ? 1 : 0);
    }

    @Override
    public boolean equals(Object obj) {
        return obj instanceof Date && ((Date) obj).mMillis == mMillis;
    }

    @Override
    public int hashCode() {
        return (int) (mMillis ^ (mMillis >>> 32));
    }

    @Override
    public Object clone() {
        return new Date(mMillis);
    }

    @Override
    public String toString() {
        return "Date(" + mMillis + ")";
    }
}
