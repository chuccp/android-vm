package android.os;

/**
 * Parcel 协议异常（AOSP android.os.BadParcelableException 同形）。
 *
 * <p>真实 Android 在以下场景抛该异常：Parcelable 类缺少 public static CREATOR、
 * 读取越界或数据长度非法、unmarshall 数据损坏。VM 侧与 AOSP 保持同一异常类型，
 * 应用侧既有的 catch (BadParcelableException) / catch (RuntimeException) 语义不变。
 */
public class BadParcelableException extends RuntimeException {

    public BadParcelableException(String msg) {
        super(msg);
    }

    public BadParcelableException(Exception cause) {
        super(cause);
    }

    public BadParcelableException(String msg, Throwable cause) {
        super(msg, cause);
    }
}
