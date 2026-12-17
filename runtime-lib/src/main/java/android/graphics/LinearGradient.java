package android.graphics;

/**
 * Android framework LinearGradient state holder. Fields are consumed by the
 * VM render pipeline (framework/render.cc) when applying a Paint shader.
 */
public class LinearGradient extends Shader {
    float x0;
    float y0;
    float x1;
    float y1;
    int[] colors;
    float[] positions;
    int tileMode;

    public LinearGradient(float x0, float y0, float x1, float y1,
                          int[] colors, float[] positions, TileMode tile) {
        if (colors == null || colors.length < 2) {
            throw new IllegalArgumentException("needs >= 2 number of colors");
        }
        if (positions != null && colors.length != positions.length) {
            throw new IllegalArgumentException("color and position arrays must be of equal length");
        }
        this.x0 = x0;
        this.y0 = y0;
        this.x1 = x1;
        this.y1 = y1;
        this.colors = colors;
        this.positions = positions;
        this.tileMode = tile == null ? 0 : tile.ordinal();
    }

    public LinearGradient(float x0, float y0, float x1, float y1,
                          int color0, int color1, TileMode tile) {
        this(x0, y0, x1, y1, new int[] {color0, color1}, null, tile);
    }
}
