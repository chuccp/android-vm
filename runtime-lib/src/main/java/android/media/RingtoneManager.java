package android.media;

/**
 * Guest 侧 android.media.RingtoneManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class RingtoneManager {

    public static final java.lang.String ACTION_RINGTONE_PICKER = "android.intent.action.RINGTONE_PICKER";
    public static final java.lang.String EXTRA_RINGTONE_DEFAULT_URI = "android.intent.extra.ringtone.DEFAULT_URI";
    public static final java.lang.String EXTRA_RINGTONE_EXISTING_URI = "android.intent.extra.ringtone.EXISTING_URI";
    public static final java.lang.String EXTRA_RINGTONE_INCLUDE_DRM = "android.intent.extra.ringtone.INCLUDE_DRM";
    public static final java.lang.String EXTRA_RINGTONE_PICKED_URI = "android.intent.extra.ringtone.PICKED_URI";
    public static final java.lang.String EXTRA_RINGTONE_SHOW_DEFAULT = "android.intent.extra.ringtone.SHOW_DEFAULT";
    public static final java.lang.String EXTRA_RINGTONE_SHOW_SILENT = "android.intent.extra.ringtone.SHOW_SILENT";
    public static final java.lang.String EXTRA_RINGTONE_TITLE = "android.intent.extra.ringtone.TITLE";
    public static final java.lang.String EXTRA_RINGTONE_TYPE = "android.intent.extra.ringtone.TYPE";
    public static final int ID_COLUMN_INDEX = 0;
    public static final int TITLE_COLUMN_INDEX = 1;
    public static final int TYPE_ALARM = 4;
    public static final int TYPE_ALL = 7;
    public static final int TYPE_NOTIFICATION = 2;
    public static final int TYPE_RINGTONE = 1;
    public static final int URI_COLUMN_INDEX = 2;

    public RingtoneManager() {
    }

    public RingtoneManager(android.app.Activity a0) {
    }

    public RingtoneManager(android.content.Context a0) {
    }

    public void setType(int a0) {
    }

    public int inferStreamType() {
        return 0;
    }

    public void setStopPreviousRingtone(boolean a0) {
    }

    public boolean getStopPreviousRingtone() {
        return false;
    }

    public void stopPreviousRingtone() {
    }

    public boolean getIncludeDrm() {
        return false;
    }

    public void setIncludeDrm(boolean a0) {
    }

    public android.database.Cursor getCursor() {
        return null;
    }

    public android.media.Ringtone getRingtone(int a0) {
        return null;
    }

    public android.net.Uri getRingtoneUri(int a0) {
        return null;
    }

    public int getRingtonePosition(android.net.Uri a0) {
        return 0;
    }

    public static android.net.Uri getValidRingtoneUri(android.content.Context a0) {
        return null;
    }

    public static android.media.Ringtone getRingtone(android.content.Context a0, android.net.Uri a1) {
        return null;
    }

    public static android.net.Uri getActualDefaultRingtoneUri(android.content.Context a0, int a1) {
        return null;
    }

    public static void setActualDefaultRingtoneUri(android.content.Context a0, int a1, android.net.Uri a2) {
    }

    public static boolean isDefault(android.net.Uri a0) {
        return false;
    }

    public static int getDefaultType(android.net.Uri a0) {
        return 0;
    }

    public static android.net.Uri getDefaultUri(int a0) {
        return null;
    }

    public static android.content.res.AssetFileDescriptor openDefaultRingtoneUri(android.content.Context a0, android.net.Uri a1) {
        return null;
    }

    public boolean hasHapticChannels(int a0) {
        return false;
    }

    public static boolean hasHapticChannels(android.net.Uri a0) {
        return false;
    }

    public static boolean hasHapticChannels(android.content.Context a0, android.net.Uri a1) {
        return false;
    }
}
