package android.util;

/** Guest 侧 android.util.Range（闭区间，Comparable 端点）。 */
public final class Range<T extends java.lang.Comparable<? super T>> {
    private final T mMin;
    private final T mMax;

    public Range(T min, T max) {
        if (min == null || max == null) throw new NullPointerException("min/max");
        mMin = min;
        mMax = max;
    }

    public static <T extends java.lang.Comparable<? super T>> android.util.Range<T> create(T min, T max) {
        return new Range<T>(min, max);
    }

    public T getLower() { return mMin; }
    public T getUpper() { return mMax; }

    public boolean contains(T value) {
        return mMin.compareTo(value) <= 0 && mMax.compareTo(value) >= 0;
    }

    @SuppressWarnings("unchecked")
    public boolean contains(android.util.Range<T> range) {
        return range != null && contains(range.mMin) && contains(range.mMax);
    }

    public T clamp(T value) {
        if (value == null) return null;
        if (mMin.compareTo(value) > 0) return mMin;
        if (mMax.compareTo(value) < 0) return mMax;
        return value;
    }

    public android.util.Range<T> intersect(T lower, T upper) {
        T min = mMin.compareTo(lower) >= 0 ? mMin : lower;
        T max = mMax.compareTo(upper) <= 0 ? mMax : upper;
        return new Range<T>(min, max);
    }

    @SuppressWarnings("unchecked")
    public android.util.Range<T> intersect(android.util.Range<T> range) {
        if (range == null) return null;
        return intersect(range.mMin, range.mMax);
    }

    public android.util.Range<T> extend(T lower, T upper) {
        T min = mMin.compareTo(lower) <= 0 ? mMin : lower;
        T max = mMax.compareTo(upper) >= 0 ? mMax : upper;
        return new Range<T>(min, max);
    }

    @SuppressWarnings("unchecked")
    public android.util.Range<T> extend(android.util.Range<T> range) {
        if (range == null) return this;
        return extend(range.mMin, range.mMax);
    }

    @Override public boolean equals(java.lang.Object o) {
        if (!(o instanceof Range)) return false;
        Range<?> other = (Range<?>) o;
        return mMin.equals(other.mMin) && mMax.equals(other.mMax);
    }

    @Override public int hashCode() {
        return 31 * mMin.hashCode() + mMax.hashCode();
    }

    @Override public java.lang.String toString() {
        return "[" + mMin + ", " + mMax + "]";
    }
}
