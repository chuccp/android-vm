package android.accounts;

/**
 * Guest 侧 android.accounts.AccountManagerFuture（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface AccountManagerFuture<V> {

    default boolean cancel(boolean a0) {
        return false;
    }

    default boolean isCancelled() {
        return false;
    }

    default boolean isDone() {
        return false;
    }

    default java.lang.Object getResult() {
        return null;
    }

    default java.lang.Object getResult(long a0, java.util.concurrent.TimeUnit a1) {
        return null;
    }
}
