package android.graphics;

/**
 * Android framework RadialGradient state holder. Fields are consumed by the
 * VM render pipeline (framework/render.cc) when applying a Paint shader.
 */
public class RadialGradient extends Shader {
    float centerX;
    float centerY;
    float radius;
    int[] colors;
    float[] stops;
    int tileMode;

    public RadialGradient(float centerX, float centerY, float radius,
                          int[] colors, float[] stops, TileMode tile) {
        if (colors == null || colors.length < 2) {
            throw new IllegalArgumentException("needs >= 2 number of colors");
        }
        if (stops != null && colors.length != stops.length) {
            throw new IllegalArgumentException("color and position arrays must be of equal length");
        }
        this.centerX = centerX;
        this.centerY = centerY;
        this.radius = radius;
        this.colors = colors;
        this.stops = stops;
        this.tileMode = tile == null ? 0 : tile.ordinal();
    }

    public RadialGradient(float centerX, float centerY, float radius,
                          long[] colorStops, float[] stops, TileMode tile) {
        this(centerX, centerY, radius, toIntColors(colorStops), stops, tile);
    }

    public RadialGradient(float centerX, float centerY, float radius,
                          long color0, long color1, TileMode tile) {
        this(centerX, centerY, radius, new int[] {(int) color0, (int) color1}, null, tile);
    }

    private static int[] toIntColors(long[] colorStops) {
        if (colorStops == null) return null;
        int[] out = new int[colorStops.length];
        for (int i = 0; i < colorStops.length; i++) out[i] = (int) colorStops[i];
        return out;
    }

    public RadialGradient(float centerX, float centerY, float radius,
                          int color0, int color1, TileMode tile) {
        this(centerX, centerY, radius, new int[] {color0, color1}, null, tile);
    }
}
