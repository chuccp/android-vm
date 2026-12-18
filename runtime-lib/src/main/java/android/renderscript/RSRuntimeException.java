package android.renderscript;

/**
 * Guest 侧 android.renderscript.RSRuntimeException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class RSRuntimeException extends java.lang.RuntimeException {

    public RSRuntimeException() {
    }

    public RSRuntimeException(java.lang.String a0) {
    }
}
