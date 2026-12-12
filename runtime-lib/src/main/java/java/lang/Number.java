package java.lang;

import java.io.Serializable;

/** VM-visible numeric superclass used by the Java atomic wrapper types. */
public abstract class Number implements Serializable {
    private static final long serialVersionUID = -8742448824652078965L;

    public byte byteValue() {
        return (byte) intValue();
    }

    public short shortValue() {
        return (short) intValue();
    }

    public abstract int intValue();

    public abstract long longValue();

    public abstract float floatValue();

    public abstract double doubleValue();
}
