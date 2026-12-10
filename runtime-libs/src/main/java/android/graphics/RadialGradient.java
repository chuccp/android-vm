package android.graphics;

/** 径向渐变（AOSP android.graphics.RadialGradient 构造面）。 */
public class RadialGradient extends Shader {
    final float centerX;
    final float centerY;
    final float radius;
    final int[] colors;
    final float[] stops;
    final int tileMode;

    public RadialGradient(float centerX, float centerY, float radius,
                          int color0, int color1, TileMode tile) {
        this(centerX, centerY, radius, new int[] {color0, color1}, null, tile);
    }

    public RadialGradient(float centerX, float centerY, float radius,
                          int[] colors, float[] stops, TileMode tile) {
        this.centerX = centerX;
        this.centerY = centerY;
        this.radius = radius;
        this.colors = colors == null ? new int[0] : colors.clone();
        this.stops = stops == null ? null : stops.clone();
        this.tileMode = tile == null ? 0 : tile.ordinal();
    }
}
