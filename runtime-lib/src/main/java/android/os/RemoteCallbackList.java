package android.os;

/**
 * Guest 侧 android.os.RemoteCallbackList（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class RemoteCallbackList<E> {

    public RemoteCallbackList() {
    }

    public boolean register(android.os.IInterface a0) {
        return false;
    }

    public boolean register(android.os.IInterface a0, java.lang.Object a1) {
        return false;
    }

    public boolean unregister(android.os.IInterface a0) {
        return false;
    }

    public void kill() {
    }

    public void onCallbackDied(android.os.IInterface a0) {
    }

    public void onCallbackDied(android.os.IInterface a0, java.lang.Object a1) {
    }

    public int beginBroadcast() {
        return 0;
    }

    public android.os.IInterface getBroadcastItem(int a0) {
        return null;
    }

    public java.lang.Object getBroadcastCookie(int a0) {
        return null;
    }

    public void finishBroadcast() {
    }

    public int getRegisteredCallbackCount() {
        return 0;
    }

    public android.os.IInterface getRegisteredCallbackItem(int a0) {
        return null;
    }

    public java.lang.Object getRegisteredCallbackCookie(int a0) {
        return null;
    }
}
