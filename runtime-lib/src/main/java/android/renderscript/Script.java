package android.renderscript;

/**
 * Guest 侧 android.renderscript.Script（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Script extends android.renderscript.BaseObj {

    public Script() {
    }

    public android.renderscript.Script.KernelID createKernelID(int a0, int a1, android.renderscript.Element a2, android.renderscript.Element a3) {
        return null;
    }

    public android.renderscript.Script.InvokeID createInvokeID(int a0) {
        return null;
    }

    public android.renderscript.Script.FieldID createFieldID(int a0, android.renderscript.Element a1) {
        return null;
    }

    public void invoke(int a0) {
    }

    public void invoke(int a0, android.renderscript.FieldPacker a1) {
    }

    public void forEach(int a0, android.renderscript.Allocation a1, android.renderscript.Allocation a2, android.renderscript.FieldPacker a3) {
    }

    public void forEach(int a0, android.renderscript.Allocation a1, android.renderscript.Allocation a2, android.renderscript.FieldPacker a3, android.renderscript.Script.LaunchOptions a4) {
    }

    public void forEach(int a0, android.renderscript.Allocation[] a1, android.renderscript.Allocation a2, android.renderscript.FieldPacker a3) {
    }

    public void forEach(int a0, android.renderscript.Allocation[] a1, android.renderscript.Allocation a2, android.renderscript.FieldPacker a3, android.renderscript.Script.LaunchOptions a4) {
    }

    public void reduce(int a0, android.renderscript.Allocation[] a1, android.renderscript.Allocation a2, android.renderscript.Script.LaunchOptions a3) {
    }

    public void bindAllocation(android.renderscript.Allocation a0, int a1) {
    }

    public void setVar(int a0, float a1) {
    }

    public float getVarF(int a0) {
        return 0.0f;
    }

    public void setVar(int a0, double a1) {
    }

    public double getVarD(int a0) {
        return 0.0;
    }

    public void setVar(int a0, int a1) {
    }

    public int getVarI(int a0) {
        return 0;
    }

    public void setVar(int a0, long a1) {
    }

    public long getVarJ(int a0) {
        return 0L;
    }

    public void setVar(int a0, boolean a1) {
    }

    public boolean getVarB(int a0) {
        return false;
    }

    public void setVar(int a0, android.renderscript.BaseObj a1) {
    }

    public void setVar(int a0, android.renderscript.FieldPacker a1) {
    }

    public void setVar(int a0, android.renderscript.FieldPacker a1, android.renderscript.Element a2, int[] a3) {
    }

    public void getVarV(int a0, android.renderscript.FieldPacker a1) {
    }

    public void setTimeZone(java.lang.String a0) {
    }

    public class Builder {

        public Builder() {
        }
    }

    public class FieldBase {

        public android.renderscript.Allocation mAllocation = null;
        public android.renderscript.Element mElement = null;

        public FieldBase() {
        }

        public void init(android.renderscript.RenderScript a0, int a1) {
        }

        public void init(android.renderscript.RenderScript a0, int a1, int a2) {
        }

        public android.renderscript.Element getElement() {
            return null;
        }

        public android.renderscript.Type getType() {
            return null;
        }

        public android.renderscript.Allocation getAllocation() {
            return null;
        }

        public void updateAllocation() {
        }
    }

    public final class FieldID extends android.renderscript.BaseObj {

        public FieldID() {
        }
    }

    public final class InvokeID extends android.renderscript.BaseObj {

        public InvokeID() {
        }
    }

    public final class KernelID extends android.renderscript.BaseObj {

        public KernelID() {
        }
    }

    public final class LaunchOptions {

        public LaunchOptions() {
        }

        public android.renderscript.Script.LaunchOptions setX(int a0, int a1) {
            return null;
        }

        public android.renderscript.Script.LaunchOptions setY(int a0, int a1) {
            return null;
        }

        public android.renderscript.Script.LaunchOptions setZ(int a0, int a1) {
            return null;
        }

        public int getXStart() {
            return 0;
        }

        public int getXEnd() {
            return 0;
        }

        public int getYStart() {
            return 0;
        }

        public int getYEnd() {
            return 0;
        }

        public int getZStart() {
            return 0;
        }

        public int getZEnd() {
            return 0;
        }
    }
}
