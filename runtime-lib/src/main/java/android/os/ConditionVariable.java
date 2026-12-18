package android.os;

/**
 * Guest 侧 android.os.ConditionVariable（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ConditionVariable {

    public ConditionVariable() {
    }

    public ConditionVariable(boolean a0) {
    }

    public void open() {
    }

    public void close() {
    }

    public void block() {
    }

    public boolean block(long a0) {
        return false;
    }
}
