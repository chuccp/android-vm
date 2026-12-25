package android.icu.util;

import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.Set;

/** android.icu.util.MeasureUnit facade (unit type/subtype pairs). */
public class MeasureUnit implements java.io.Serializable {
    private final String type;
    private final String subtype;

    protected MeasureUnit(String type, String subtype) { this.type = type; this.subtype = subtype; }
    public static MeasureUnit getInstance(String type, String subtype) { return new MeasureUnit(type, subtype); }
    public String getType() { return type; }
    public String getSubtype() { return subtype; }
    public static Set<MeasureUnit> getAvailable() {
        Set<MeasureUnit> s = new LinkedHashSet<>();
        for (String[] p : new String[][] { {"length","meter"}, {"length","kilometer"}, {"length","foot"}, {"duration","second"}, {"duration","minute"}, {"duration","hour"}, {"temperature","celsius"}, {"temperature","fahrenheit"}, {"mass","kilogram"}, {"mass","gram"}, {"volume","liter"}, {"speed","kilometer-per-hour"}, {"digital","byte"}, {"digital","gigabyte"}, {"angle","degree"}, {"area","square-meter"}}) {
            s.add(new MeasureUnit(p[0], p[1]));
        }
        return Collections.unmodifiableSet(s);
    }
    @Override public boolean equals(Object o) {
        return o instanceof MeasureUnit && type.equals(((MeasureUnit) o).type) && subtype.equals(((MeasureUnit) o).subtype);
    }
    @Override public int hashCode() { return type.hashCode() * 31 + subtype.hashCode(); }
    @Override public String toString() { return subtype; }
}
