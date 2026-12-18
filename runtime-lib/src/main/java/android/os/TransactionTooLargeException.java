package android.os;

/**
 * Guest 侧 android.os.TransactionTooLargeException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TransactionTooLargeException extends android.os.RemoteException {

    public TransactionTooLargeException() {
    }

    public TransactionTooLargeException(java.lang.String a0) {
    }
}
