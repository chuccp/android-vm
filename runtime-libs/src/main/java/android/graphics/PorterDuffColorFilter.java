package android.graphics;

/** Porter-Duff tint filter used by Paint and Drawable state lists. */
public class PorterDuffColorFilter extends ColorFilter {
    final int color;
    final PorterDuff.Mode mode;

    public PorterDuffColorFilter(int color, PorterDuff.Mode mode) {
        this.color = color;
        this.mode = mode == null ? PorterDuff.Mode.SRC_ATOP : mode;
    }
}
