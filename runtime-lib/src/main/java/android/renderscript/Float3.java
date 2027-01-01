package android.renderscript;

/** AOSP 同形的三维浮点向量容器（RenderScript 兼容类型）。 */
public class Float3 {
    public float x;
    public float y;
    public float z;

    public Float3() {
    }

    public Float3(float x, float y, float z) {
        this.x = x;
        this.y = y;
        this.z = z;
    }
}
