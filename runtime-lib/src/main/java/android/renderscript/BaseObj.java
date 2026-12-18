package android.renderscript;

/**
 * Guest 侧 android.renderscript.BaseObj（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class BaseObj {

    public BaseObj() {
    }

    public void setName(java.lang.String a0) {
    }

    public java.lang.String getName() {
        return null;
    }

    public void finalize() {
    }

    public void destroy() {
    }

    public int hashCode() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }
}
