package android.service.notification;

import android.app.Service;
import android.content.ComponentName;
import android.content.Intent;
import android.os.IBinder;

/**
 * android.service.notification.NotificationListenerService（AOSP 公开面补齐）。
 *
 * <p>Guest 无通知监听授权：服务可绑定但不会收到系统通知回调。
 */
public class NotificationListenerService extends Service {
    public static final int HINT_HOST_DISABLE_EFFECTS = 1;
    public static final int HINT_HOST_DISABLE_CALL_EFFECTS = 2;
    public static final int HINT_HOST_DISABLE_NOTIFICATION_EFFECTS = 4;
    public static final int INTERRUPTION_FILTER_ALL = 1;
    public static final int INTERRUPTION_FILTER_PRIORITY = 2;
    public static final int INTERRUPTION_FILTER_NONE = 3;
    public static final int INTERRUPTION_FILTER_ALARMS = 4;
    public static final int SUPPRESSED_EFFECT_SCREEN_OFF = 1;
    public static final int SUPPRESSED_EFFECT_SCREEN_ON = 2;

    private IBinder mToken;

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    public void onListenerConnected() {
    }

    public void onListenerDisconnected() {
    }

    public void onNotificationPosted(StatusBarNotification sbn) {
    }

    public void onNotificationPosted(StatusBarNotification sbn, RankingMap rankingMap) {
    }

    public void onNotificationRemoved(StatusBarNotification sbn) {
    }

    public void onNotificationRemoved(StatusBarNotification sbn, RankingMap rankingMap) {
    }

    public void onNotificationRankingUpdate(RankingMap rankingMap) {
    }

    public void onNotificationChannelModified(String pkg, android.os.UserHandle user,
                                              android.app.NotificationChannel channel,
                                              int modificationType) {
    }

    public void onNotificationChannelGroupModified(String pkg, android.os.UserHandle user,
                                                   android.app.NotificationChannelGroup group,
                                                   int modificationType) {
    }

    public void requestRebind(ComponentName componentName) {
    }

    public final void requestUnbind() {
    }

    public StatusBarNotification[] getActiveNotifications() {
        return new StatusBarNotification[0];
    }

    public StatusBarNotification[] getActiveNotifications(String[] keys) {
        return new StatusBarNotification[0];
    }

    public RankingMap getCurrentRanking() {
        return new RankingMap(new String[0]);
    }

    public void cancelNotification(String key) {
    }

    public void cancelAllNotifications() {
    }

    public void setInterruptionFilter(int interruptionFilter) {
    }

    public int getInterruptionFilter() {
        return INTERRUPTION_FILTER_ALL;
    }

    public static class RankingMap {
        private final String[] mKeys;

        RankingMap(String[] keys) {
            mKeys = keys != null ? keys : new String[0];
        }

        public int getOrder(String key) {
            return 0;
        }

        public boolean getRanking(String key, Ranking ranking) {
            return false;
        }

        public String[] getOrderedKeys() {
            return mKeys;
        }
    }

    public static class Ranking {
        public static final int USER_SENTIMENT_POSITIVE = 1;
        public static final int USER_SENTIMENT_NEUTRAL = 0;
        public static final int USER_SENTIMENT_NEGATIVE = -1;
        public CharSequence getChannel() { return null; }
        public int getImportance() { return 0; }
        public boolean isAmbient() { return false; }
        public int getVisibilityOverride() { return 0; }
    }
}
