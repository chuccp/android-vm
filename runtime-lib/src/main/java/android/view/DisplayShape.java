package android.view;

import android.graphics.Path;
import android.graphics.RectF;
import android.os.Parcel;
import android.os.Parcelable;

/** Physical display outline represented as a path. */
public final class DisplayShape implements Parcelable {
    private final Path path;
    private final RectF bounds;

    DisplayShape(Path path) {
        this.path = new Path(path == null ? new Path() : path);
        bounds = new RectF();
        this.path.computeBounds(bounds, true);
    }

    private DisplayShape(Parcel in) {
        int fill = in.readInt();
        float[] ops = in.createFloatArray();
        path = new Path();
        path.setOperations(ops);
        Path.FillType[] types = Path.FillType.values();
        if (fill >= 0 && fill < types.length) path.setFillType(types[fill]);
        bounds = new RectF();
        path.computeBounds(bounds, true);
    }

    public Path getPath() { return new Path(path); }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(path.getFillTypeOrdinal());
        out.writeFloatArray(path.copyOperations());
    }
    @Override public boolean equals(Object other) {
        return other instanceof DisplayShape && path.equals(((DisplayShape) other).path);
    }
    @Override public int hashCode() { return path.hashCode(); }
    @Override public String toString() { return "DisplayShape{" + bounds + '}'; }
    public static final Parcelable.Creator<DisplayShape> CREATOR =
            new Parcelable.Creator<DisplayShape>() {
                @Override public DisplayShape createFromParcel(Parcel in) {
                    return new DisplayShape(in);
                }
                @Override public DisplayShape[] newArray(int size) {
                    return new DisplayShape[size];
                }
            };
}
