package android.icu.util;

/** android.icu.util.Measure(Number, MeasureUnit). */
public class Measure implements java.io.Serializable {
    private final Number number;
    private final MeasureUnit unit;
    public Measure(Number number, MeasureUnit unit) { this.number = number; this.unit = unit; }
    public Number getNumber() { return number; }
    public MeasureUnit getUnit() { return unit; }
    @Override public boolean equals(Object o) {
        if (!(o instanceof Measure)) return false;
        Measure m = (Measure) o;
        return number.equals(m.number) && (unit == null ? m.unit == null : unit.equals(m.unit));
    }
    @Override public int hashCode() { return number.hashCode() * 31 + (unit != null ? unit.hashCode() : 0); }
    @Override public String toString() { return number + " " + unit; }
}
