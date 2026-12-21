package android.app.servertransaction;

import java.util.ArrayList;
import java.util.List;

/**
 * AOSP android.app.servertransaction.ClientTransaction：服务端下发给
 * ActivityThread 的事务容器。冷启动时 LAUNCH_ACTIVITY 消息（what=159）的
 * obj 即本类实例，mActivityCallbacks 内携带 LaunchActivityItem。
 */
public final class ClientTransaction {
    private List<Object> mActivityCallbacks = new ArrayList<>();

    public ClientTransaction() {
    }

    public void addCallback(Object item) {
        if (mActivityCallbacks == null) {
            mActivityCallbacks = new ArrayList<>();
        }
        mActivityCallbacks.add(item);
    }

    public List<Object> getCallbacks() {
        return mActivityCallbacks;
    }

    @Override
    public String toString() {
        return "ClientTransaction{" + mActivityCallbacks + "}";
    }
}