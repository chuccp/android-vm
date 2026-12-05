package android.view;

import android.graphics.Point;
import android.os.Parcel;
import android.os.Parcelable;

/** Rounded display-corner geometry. */
public final class RoundedCorner implements Parcelable {
    public static final int POSITION_TOP_LEFT = 0;
    public static final int POSITION_TOP_RIGHT = 1;
    public static final int POSITION_BOTTOM_RIGHT = 2;
    public static final int POSITION_BOTTOM_LEFT = 3;

    private final int position;
    private final int radius;
    private final Point center;

    public RoundedCorner(int position, int radius, int centerX, int centerY) {
        if (position < POSITION_TOP_LEFT || position > POSITION_BOTTOM_LEFT) {
            throw new IllegalArgumentException("Invalid position: " + position);
        }
        this.position = position;
        this.radius = radius;
        this.center = new Point(centerX, centerY);
    }

    private RoundedCorner(Parcel in) {
        position = in.readInt();
        radius = in.readInt();
        center = new Point(in.readInt(), in.readInt());
    }

    public int getPosition() { return position; }
    public int getRadius() { return radius; }
    public Point getCenter() { return new Point(center); }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(position);
        out.writeInt(radius);
        out.writeInt(center.x);
        out.writeInt(center.y);
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof RoundedCorner)) return false;
        RoundedCorner corner = (RoundedCorner) other;
        return position == corner.position && radius == corner.radius
                && center.equals(corner.center);
    }
    @Override public int hashCode() {
        return 31 * (31 * position + radius) + center.hashCode();
    }
    @Override public String toString() {
        return "RoundedCorner{position=" + position + ", radius=" + radius
                + ", center=" + center + '}';
    }
    public static final Parcelable.Creator<RoundedCorner> CREATOR =
            new Parcelable.Creator<RoundedCorner>() {
                @Override public RoundedCorner createFromParcel(Parcel in) {
                    return new RoundedCorner(in);
                }
                @Override public RoundedCorner[] newArray(int size) {
                    return new RoundedCorner[size];
                }
            };
}
