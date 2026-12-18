package android.graphics;

/**
 * Guest 侧 android.graphics.RenderEffect（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RenderEffect {

    public RenderEffect() {
    }

    public static android.graphics.RenderEffect createOffsetEffect(float a0, float a1) {
        return null;
    }

    public static android.graphics.RenderEffect createOffsetEffect(float a0, float a1, android.graphics.RenderEffect a2) {
        return null;
    }

    public static android.graphics.RenderEffect createBlurEffect(float a0, float a1, android.graphics.RenderEffect a2, android.graphics.Shader.TileMode a3) {
        return null;
    }

    public static android.graphics.RenderEffect createBlurEffect(float a0, float a1, android.graphics.Shader.TileMode a2) {
        return null;
    }

    public static android.graphics.RenderEffect createBitmapEffect(android.graphics.Bitmap a0) {
        return null;
    }

    public static android.graphics.RenderEffect createBitmapEffect(android.graphics.Bitmap a0, android.graphics.Rect a1, android.graphics.Rect a2) {
        return null;
    }

    public static android.graphics.RenderEffect createColorFilterEffect(android.graphics.ColorFilter a0, android.graphics.RenderEffect a1) {
        return null;
    }

    public static android.graphics.RenderEffect createColorFilterEffect(android.graphics.ColorFilter a0) {
        return null;
    }

    public static android.graphics.RenderEffect createBlendModeEffect(android.graphics.RenderEffect a0, android.graphics.RenderEffect a1, android.graphics.BlendMode a2) {
        return null;
    }

    public static android.graphics.RenderEffect createChainEffect(android.graphics.RenderEffect a0, android.graphics.RenderEffect a1) {
        return null;
    }

    public static android.graphics.RenderEffect createShaderEffect(android.graphics.Shader a0) {
        return null;
    }

    public static android.graphics.RenderEffect createRuntimeShaderEffect(android.graphics.RuntimeShader a0, java.lang.String a1) {
        return null;
    }
}
