package android.accounts;

/**
 * Guest 侧 android.accounts.NetworkErrorException（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class NetworkErrorException extends android.accounts.AccountsException {

    public NetworkErrorException() {
    }

    public NetworkErrorException(java.lang.String a0) {
    }

    public NetworkErrorException(java.lang.String a0, java.lang.Throwable a1) {
    }

    public NetworkErrorException(java.lang.Throwable a0) {
    }
}
