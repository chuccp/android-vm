package android.graphics;

/** AOSP android.graphics.PorterDuffColorFilter（颜色 + PorterDuff 模式滤镜）。 */
public class PorterDuffColorFilter extends ColorFilter {
    private final int color;
    private final PorterDuff.Mode mode;

    public PorterDuffColorFilter(int color, PorterDuff.Mode mode) {
        this.color = color;
        this.mode = mode;
    }

    public PorterDuffColorFilter(int color, int mode) {
        this.color = color;
        PorterDuff.Mode[] modes = PorterDuff.Mode.values();
        this.mode = modes[Math.max(0, Math.min(mode, modes.length - 1))];
    }

    public int getColor() {
        return color;
    }

    public PorterDuff.Mode getMode() {
        return mode;
    }

    @Override
    public boolean equals(Object object) {
        if (this == object) return true;
        if (!(object instanceof PorterDuffColorFilter)) return false;
        PorterDuffColorFilter other = (PorterDuffColorFilter) object;
        return color == other.color && mode == other.mode;
    }

    @Override
    public int hashCode() {
        return 31 * color + (mode != null ? mode.hashCode() : 0);
    }
}
