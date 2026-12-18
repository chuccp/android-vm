package android.renderscript;

/**
 * Guest 侧 android.renderscript.ScriptIntrinsicBlur（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ScriptIntrinsicBlur extends android.renderscript.ScriptIntrinsic {

    public ScriptIntrinsicBlur() {
    }

    public static android.renderscript.ScriptIntrinsicBlur create(android.renderscript.RenderScript a0, android.renderscript.Element a1) {
        return null;
    }

    public void setInput(android.renderscript.Allocation a0) {
    }

    public void setRadius(float a0) {
    }

    public void forEach(android.renderscript.Allocation a0) {
    }

    public void forEach(android.renderscript.Allocation a0, android.renderscript.Script.LaunchOptions a1) {
    }

    public android.renderscript.Script.KernelID getKernelID() {
        return null;
    }

    public android.renderscript.Script.FieldID getFieldID_Input() {
        return null;
    }
}
