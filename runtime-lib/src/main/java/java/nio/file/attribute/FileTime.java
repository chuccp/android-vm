package java.nio.file.attribute;

import java.time.Instant;
import java.util.concurrent.TimeUnit;

/** Represents the value of a file's time stamp attribute. */
public final class FileTime implements Comparable<FileTime> {
    private final long value; // nanoseconds since epoch

    private FileTime(long value) {
        this.value = value;
    }

    public static FileTime from(long value, TimeUnit unit) {
        if (unit == null) throw new NullPointerException("unit");
        return new FileTime(unit.toNanos(value));
    }

    public static FileTime from(Instant instant) {
        if (instant == null) throw new NullPointerException("instant");
        long seconds = instant.getEpochSecond();
        int nanos = instant.getNano();
        return new FileTime(seconds * 1_000_000_000L + nanos);
    }

    public static FileTime fromMillis(long value) {
        return new FileTime(value * 1_000_000L);
    }

    public long to(TimeUnit unit) {
        if (unit == null) throw new NullPointerException("unit");
        return unit.convert(value, TimeUnit.NANOSECONDS);
    }

    public long toMillis() {
        long millis = value / 1_000_000L;
        if (value < 0 && value % 1_000_000L != 0) millis--;
        return millis;
    }

    public Instant toInstant() {
        long seconds = value / 1_000_000_000L;
        long nanos = value % 1_000_000_000L;
        if (nanos < 0) {
            nanos += 1_000_000_000L;
            seconds--;
        }
        return Instant.ofEpochSecond(seconds, nanos);
    }

    @Override
    public int compareTo(FileTime other) {
        if (other == null) throw new NullPointerException();
        return value < other.value ? -1 : (value == other.value ? 0 : 1);
    }

    @Override
    public boolean equals(Object obj) {
        return obj instanceof FileTime && ((FileTime) obj).value == value;
    }

    @Override
    public int hashCode() {
        return (int) (value ^ (value >>> 32));
    }

    @Override
    public String toString() {
        return toInstant().toString();
    }
}
