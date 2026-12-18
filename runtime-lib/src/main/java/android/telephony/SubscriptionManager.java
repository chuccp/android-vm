package android.telephony;

/**
 * Guest 侧 android.telephony.SubscriptionManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class SubscriptionManager {

    public static final java.lang.String ACTION_DEFAULT_SMS_SUBSCRIPTION_CHANGED = "android.telephony.action.DEFAULT_SMS_SUBSCRIPTION_CHANGED";
    public static final java.lang.String ACTION_DEFAULT_SUBSCRIPTION_CHANGED = "android.telephony.action.DEFAULT_SUBSCRIPTION_CHANGED";
    public static final java.lang.String ACTION_MANAGE_SUBSCRIPTION_PLANS = "android.telephony.action.MANAGE_SUBSCRIPTION_PLANS";
    public static final java.lang.String ACTION_REFRESH_SUBSCRIPTION_PLANS = "android.telephony.action.REFRESH_SUBSCRIPTION_PLANS";
    public static final int D2D_SHARING_ALL = 3;
    public static final int D2D_SHARING_ALL_CONTACTS = 1;
    public static final int D2D_SHARING_DISABLED = 0;
    public static final int D2D_SHARING_SELECTED_CONTACTS = 2;
    public static final java.lang.String D2D_STATUS_SHARING = "d2d_sharing_status";
    public static final java.lang.String D2D_STATUS_SHARING_SELECTED_CONTACTS = "d2d_sharing_contacts";
    public static final int DATA_ROAMING_DISABLE = 0;
    public static final int DATA_ROAMING_ENABLE = 1;
    public static final int DEFAULT_SUBSCRIPTION_ID = 2147483647;
    public static final java.lang.String EXTRA_SLOT_INDEX = "android.telephony.extra.SLOT_INDEX";
    public static final java.lang.String EXTRA_SUBSCRIPTION_INDEX = "android.telephony.extra.SUBSCRIPTION_INDEX";
    public static final int INVALID_SIM_SLOT_INDEX = -1;
    public static final int INVALID_SUBSCRIPTION_ID = -1;
    public static final int PHONE_NUMBER_SOURCE_CARRIER = 2;
    public static final int PHONE_NUMBER_SOURCE_IMS = 3;
    public static final int PHONE_NUMBER_SOURCE_UICC = 1;
    public static final int SERVICE_CAPABILITY_DATA = 3;
    public static final int SERVICE_CAPABILITY_SMS = 2;
    public static final int SERVICE_CAPABILITY_VOICE = 1;
    public static final int SUBSCRIPTION_TYPE_LOCAL_SIM = 0;
    public static final int SUBSCRIPTION_TYPE_REMOTE_SIM = 1;
    public static final int USAGE_SETTING_DATA_CENTRIC = 2;
    public static final int USAGE_SETTING_DEFAULT = 0;
    public static final int USAGE_SETTING_UNKNOWN = -1;
    public static final int USAGE_SETTING_VOICE_CENTRIC = 1;

    public SubscriptionManager() {
    }

    public static android.telephony.SubscriptionManager from(android.content.Context a0) {
        return null;
    }

    public void addOnSubscriptionsChangedListener(android.telephony.SubscriptionManager.OnSubscriptionsChangedListener a0) {
    }

    public void addOnSubscriptionsChangedListener(java.util.concurrent.Executor a0, android.telephony.SubscriptionManager.OnSubscriptionsChangedListener a1) {
    }

    public void removeOnSubscriptionsChangedListener(android.telephony.SubscriptionManager.OnSubscriptionsChangedListener a0) {
    }

    public void addOnOpportunisticSubscriptionsChangedListener(java.util.concurrent.Executor a0, android.telephony.SubscriptionManager.OnOpportunisticSubscriptionsChangedListener a1) {
    }

    public void removeOnOpportunisticSubscriptionsChangedListener(android.telephony.SubscriptionManager.OnOpportunisticSubscriptionsChangedListener a0) {
    }

    public android.telephony.SubscriptionInfo getActiveSubscriptionInfo(int a0) {
        return null;
    }

    public android.telephony.SubscriptionInfo getActiveSubscriptionInfoForSimSlotIndex(int a0) {
        return null;
    }

    public java.util.List getAllSubscriptionInfoList() {
        return null;
    }

    public java.util.List getActiveSubscriptionInfoList() {
        return null;
    }

    public java.util.List getCompleteActiveSubscriptionInfoList() {
        return null;
    }

    public java.util.List getAccessibleSubscriptionInfoList() {
        return null;
    }

    public int getActiveSubscriptionInfoCount() {
        return 0;
    }

    public int getActiveSubscriptionInfoCountMax() {
        return 0;
    }

    public static int getSlotIndex(int a0) {
        return 0;
    }

    public int[] getSubscriptionIds(int a0) {
        return null;
    }

    public static int getSubscriptionId(int a0) {
        return 0;
    }

    public static int getDefaultSubscriptionId() {
        return 0;
    }

    public static int getDefaultVoiceSubscriptionId() {
        return 0;
    }

    public static int getDefaultSmsSubscriptionId() {
        return 0;
    }

    public static int getDefaultDataSubscriptionId() {
        return 0;
    }

    public static boolean isValidSubscriptionId(int a0) {
        return false;
    }

    public static boolean isUsableSubscriptionId(int a0) {
        return false;
    }

    public boolean isNetworkRoaming(int a0) {
        return false;
    }

    public boolean isActiveSubscriptionId(int a0) {
        return false;
    }

    public java.util.List getSubscriptionPlans(int a0) {
        return null;
    }

    public void setSubscriptionPlans(int a0, java.util.List a1) {
    }

    public void setSubscriptionPlans(int a0, java.util.List a1, long a2) {
    }

    public void setSubscriptionOverrideUnmetered(int a0, boolean a1, long a2) {
    }

    public void setSubscriptionOverrideUnmetered(int a0, boolean a1, int[] a2, long a3) {
    }

    public void setSubscriptionOverrideCongested(int a0, boolean a1, long a2) {
    }

    public void setSubscriptionOverrideCongested(int a0, boolean a1, int[] a2, long a3) {
    }

    public boolean canManageSubscription(android.telephony.SubscriptionInfo a0) {
        return false;
    }

    public java.util.List getOpportunisticSubscriptions() {
        return null;
    }

    public void switchToSubscription(int a0, android.app.PendingIntent a1) {
    }

    public boolean setOpportunistic(boolean a0, int a1) {
        return false;
    }

    public android.os.ParcelUuid createSubscriptionGroup(java.util.List a0) {
        return null;
    }

    public void addSubscriptionsIntoGroup(java.util.List a0, android.os.ParcelUuid a1) {
    }

    public void removeSubscriptionsFromGroup(java.util.List a0, android.os.ParcelUuid a1) {
    }

    public java.util.List getSubscriptionsInGroup(android.os.ParcelUuid a0) {
        return null;
    }

    public void setDeviceToDeviceStatusSharingPreference(int a0, int a1) {
    }

    public int getDeviceToDeviceStatusSharingPreference(int a0) {
        return 0;
    }

    public void setDeviceToDeviceStatusSharingContacts(int a0, java.util.List a1) {
    }

    public java.util.List getDeviceToDeviceStatusSharingContacts(int a0) {
        return null;
    }

    public static int getActiveDataSubscriptionId() {
        return 0;
    }

    public java.lang.String getPhoneNumber(int a0, int a1) {
        return null;
    }

    public java.lang.String getPhoneNumber(int a0) {
        return null;
    }

    public void setCarrierPhoneNumber(int a0, java.lang.String a1) {
    }

    public class OnOpportunisticSubscriptionsChangedListener {

        public OnOpportunisticSubscriptionsChangedListener() {
        }

        public void onOpportunisticSubscriptionsChanged() {
        }
    }

    public class OnSubscriptionsChangedListener {

        public OnSubscriptionsChangedListener() {
        }

        public void onSubscriptionsChanged() {
        }
    }
}
