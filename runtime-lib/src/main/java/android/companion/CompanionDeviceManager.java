package android.companion;

import android.content.ComponentName;
import android.content.IntentSender;
import android.os.Handler;
import java.util.ArrayList;
import java.util.List;

/**
 * android.companion.CompanionDeviceManager（AOSP 公开面补齐）。
 *
 * <p>Guest 无伴生设备服务：关联查询为空列表，发起关联回调设备未找到。
 */
public final class CompanionDeviceManager {
    private static final CompanionDeviceManager sInstance = new CompanionDeviceManager();

    public static CompanionDeviceManager getInstance() {
        return sInstance;
    }

    CompanionDeviceManager() {
    }

    public static abstract class Callback {
        public void onDeviceFound(IntentSender chooserLauncher) {
        }

        public void onFailure(CharSequence error) {
        }

        public void onAssociationPending(android.content.Intent intent) {
        }

        public void onAssociationCreated(AssociationInfo association) {
        }
    }

    public void associate(AssociationRequest request, Callback callback, Handler handler) {
        if (callback != null) {
            callback.onFailure("Companion device association is not supported");
        }
    }

    public void requestNotificationAccess(ComponentName component) {
    }

    public boolean hasNotificationAccess(ComponentName component) {
        return false;
    }

    public List<AssociationInfo> getAssociations() {
        return new ArrayList<>();
    }

    public void disassociate(String deviceMacAddress) {
    }

    public void startObservingDevicePresence(String deviceMacAddress) {
    }

    public void stopObservingDevicePresence(String deviceMacAddress) {
    }
}
