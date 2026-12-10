package android.graphics;

/**
 * 线性渐变（AOSP android.graphics.LinearGradient 构造面）。
 * 生成补源：RecyclerView item 背景/骨架屏大量使用渐变，类缺失会在
 * measure 内抛 NoClassDefFoundError 中止整窗遍历。
 */
public class LinearGradient extends Shader {
    final float x0;
    final float y0;
    final float x1;
    final float y1;
    final int[] colors;
    final float[] positions;
    final int tileMode;

    public LinearGradient(float x0, float y0, float x1, float y1,
                          int color0, int color1, TileMode tile) {
        this(x0, y0, x1, y1, new int[] {color0, color1}, null, tile);
    }

    public LinearGradient(float x0, float y0, float x1, float y1,
                          int[] colors, float[] positions, TileMode tile) {
        this.x0 = x0;
        this.y0 = y0;
        this.x1 = x1;
        this.y1 = y1;
        this.colors = colors == null ? new int[0] : colors.clone();
        this.positions = positions == null ? null : positions.clone();
        this.tileMode = tile == null ? 0 : tile.ordinal();
    }
}
