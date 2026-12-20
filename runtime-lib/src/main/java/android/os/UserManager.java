package android.os;

/**
 * Guest 侧 android.os.UserManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class UserManager {

    public static final java.lang.String ALLOW_PARENT_PROFILE_APP_LINKING = "allow_parent_profile_app_linking";
    public static final java.lang.String DISALLOW_ADD_MANAGED_PROFILE = "no_add_managed_profile";
    public static final java.lang.String DISALLOW_ADD_PRIVATE_PROFILE = "no_add_private_profile";
    public static final java.lang.String DISALLOW_ADD_USER = "no_add_user";
    public static final java.lang.String DISALLOW_ADD_WIFI_CONFIG = "no_add_wifi_config";
    public static final java.lang.String DISALLOW_ADJUST_VOLUME = "no_adjust_volume";
    public static final java.lang.String DISALLOW_AIRPLANE_MODE = "no_airplane_mode";
    public static final java.lang.String DISALLOW_AMBIENT_DISPLAY = "no_ambient_display";
    public static final java.lang.String DISALLOW_APPS_CONTROL = "no_control_apps";
    public static final java.lang.String DISALLOW_ASSIST_CONTENT = "no_assist_content";
    public static final java.lang.String DISALLOW_AUTOFILL = "no_autofill";
    public static final java.lang.String DISALLOW_BLUETOOTH = "no_bluetooth";
    public static final java.lang.String DISALLOW_BLUETOOTH_SHARING = "no_bluetooth_sharing";
    public static final java.lang.String DISALLOW_CAMERA_TOGGLE = "disallow_camera_toggle";
    public static final java.lang.String DISALLOW_CELLULAR_2G = "no_cellular_2g";
    public static final java.lang.String DISALLOW_CHANGE_WIFI_STATE = "no_change_wifi_state";
    public static final java.lang.String DISALLOW_CONFIG_BLUETOOTH = "no_config_bluetooth";
    public static final java.lang.String DISALLOW_CONFIG_BRIGHTNESS = "no_config_brightness";
    public static final java.lang.String DISALLOW_CONFIG_CELL_BROADCASTS = "no_config_cell_broadcasts";
    public static final java.lang.String DISALLOW_CONFIG_CREDENTIALS = "no_config_credentials";
    public static final java.lang.String DISALLOW_CONFIG_DATE_TIME = "no_config_date_time";
    public static final java.lang.String DISALLOW_CONFIG_DEFAULT_APPS = "disallow_config_default_apps";
    public static final java.lang.String DISALLOW_CONFIG_LOCALE = "no_config_locale";
    public static final java.lang.String DISALLOW_CONFIG_LOCATION = "no_config_location";
    public static final java.lang.String DISALLOW_CONFIG_MOBILE_NETWORKS = "no_config_mobile_networks";
    public static final java.lang.String DISALLOW_CONFIG_PRIVATE_DNS = "disallow_config_private_dns";
    public static final java.lang.String DISALLOW_CONFIG_SCREEN_TIMEOUT = "no_config_screen_timeout";
    public static final java.lang.String DISALLOW_CONFIG_TETHERING = "no_config_tethering";
    public static final java.lang.String DISALLOW_CONFIG_VPN = "no_config_vpn";
    public static final java.lang.String DISALLOW_CONFIG_WIFI = "no_config_wifi";
    public static final java.lang.String DISALLOW_CONTENT_CAPTURE = "no_content_capture";
    public static final java.lang.String DISALLOW_CONTENT_SUGGESTIONS = "no_content_suggestions";
    public static final java.lang.String DISALLOW_CREATE_WINDOWS = "no_create_windows";
    public static final java.lang.String DISALLOW_CROSS_PROFILE_COPY_PASTE = "no_cross_profile_copy_paste";
    public static final java.lang.String DISALLOW_DATA_ROAMING = "no_data_roaming";
    public static final java.lang.String DISALLOW_DEBUGGING_FEATURES = "no_debugging_features";
    public static final java.lang.String DISALLOW_FACTORY_RESET = "no_factory_reset";
    public static final java.lang.String DISALLOW_FUN = "no_fun";
    public static final java.lang.String DISALLOW_GRANT_ADMIN = "no_grant_admin";
    public static final java.lang.String DISALLOW_INSTALL_APPS = "no_install_apps";
    public static final java.lang.String DISALLOW_INSTALL_UNKNOWN_SOURCES = "no_install_unknown_sources";
    public static final java.lang.String DISALLOW_INSTALL_UNKNOWN_SOURCES_GLOBALLY = "no_install_unknown_sources_globally";
    public static final java.lang.String DISALLOW_MICROPHONE_TOGGLE = "disallow_microphone_toggle";
    public static final java.lang.String DISALLOW_MODIFY_ACCOUNTS = "no_modify_accounts";
    public static final java.lang.String DISALLOW_MOUNT_PHYSICAL_MEDIA = "no_physical_media";
    public static final java.lang.String DISALLOW_NEAR_FIELD_COMMUNICATION_RADIO = "no_near_field_communication_radio";
    public static final java.lang.String DISALLOW_NETWORK_RESET = "no_network_reset";
    public static final java.lang.String DISALLOW_OUTGOING_BEAM = "no_outgoing_beam";
    public static final java.lang.String DISALLOW_OUTGOING_CALLS = "no_outgoing_calls";
    public static final java.lang.String DISALLOW_PRINTING = "no_printing";
    public static final java.lang.String DISALLOW_REMOVE_MANAGED_PROFILE = "no_remove_managed_profile";
    public static final java.lang.String DISALLOW_REMOVE_USER = "no_remove_user";
    public static final java.lang.String DISALLOW_SAFE_BOOT = "no_safe_boot";
    public static final java.lang.String DISALLOW_SET_USER_ICON = "no_set_user_icon";
    public static final java.lang.String DISALLOW_SET_WALLPAPER = "no_set_wallpaper";
    public static final java.lang.String DISALLOW_SHARE_INTO_MANAGED_PROFILE = "no_sharing_into_profile";
    public static final java.lang.String DISALLOW_SHARE_LOCATION = "no_share_location";
    public static final java.lang.String DISALLOW_SHARING_ADMIN_CONFIGURED_WIFI = "no_sharing_admin_configured_wifi";
    public static final java.lang.String DISALLOW_SIM_GLOBALLY = "no_sim_globally";
    public static final java.lang.String DISALLOW_SMS = "no_sms";
    public static final java.lang.String DISALLOW_SYSTEM_ERROR_DIALOGS = "no_system_error_dialogs";
    public static final java.lang.String DISALLOW_ULTRA_WIDEBAND_RADIO = "no_ultra_wideband_radio";
    public static final java.lang.String DISALLOW_UNIFIED_PASSWORD = "no_unified_password";
    public static final java.lang.String DISALLOW_UNINSTALL_APPS = "no_uninstall_apps";
    public static final java.lang.String DISALLOW_UNMUTE_MICROPHONE = "no_unmute_microphone";
    public static final java.lang.String DISALLOW_USB_FILE_TRANSFER = "no_usb_file_transfer";
    public static final java.lang.String DISALLOW_USER_SWITCH = "no_user_switch";
    public static final java.lang.String DISALLOW_WIFI_DIRECT = "no_wifi_direct";
    public static final java.lang.String DISALLOW_WIFI_TETHERING = "no_wifi_tethering";
    public static final java.lang.String ENSURE_VERIFY_APPS = "ensure_verify_apps";
    public static final java.lang.String KEY_RESTRICTIONS_PENDING = "restrictions_pending";
    public static final int QUIET_MODE_DISABLE_ONLY_IF_CREDENTIAL_NOT_REQUIRED = 1;
    public static final int USER_CREATION_FAILED_NOT_PERMITTED = 1;
    public static final int USER_CREATION_FAILED_NO_MORE_USERS = 2;
    public static final int USER_OPERATION_ERROR_CURRENT_USER = 4;
    public static final int USER_OPERATION_ERROR_LOW_STORAGE = 5;
    public static final int USER_OPERATION_ERROR_MANAGED_PROFILE = 2;
    public static final int USER_OPERATION_ERROR_MAX_RUNNING_USERS = 3;
    public static final int USER_OPERATION_ERROR_MAX_USERS = 6;
    public static final int USER_OPERATION_ERROR_UNKNOWN = 1;
    public static final int USER_OPERATION_SUCCESS = 0;
    public static final java.lang.String USER_TYPE_PROFILE_CLONE = "android.os.usertype.profile.CLONE";
    public static final java.lang.String USER_TYPE_PROFILE_MANAGED = "android.os.usertype.profile.MANAGED";
    public static final java.lang.String USER_TYPE_PROFILE_PRIVATE = "android.os.usertype.profile.PRIVATE";

    public UserManager() {
    }

    public static boolean supportsMultipleUsers() {
        return false;
    }

    public static boolean isHeadlessSystemUserMode() {
        return false;
    }

    public java.lang.String getUserName() {
        return null;
    }

    public boolean isUserAGoat() {
        return false;
    }

    // VM 内项目始终运行在已解锁的主用户（user 0）上（与真实 Android 应用进程
    // 仅在用户解锁后启动的语义一致；directBootAware 除外）。
    public boolean isSystemUser() {
        return true;
    }

    public boolean isAdminUser() {
        return true;
    }

    public boolean isDemoUser() {
        return false;
    }

    public boolean isProfile() {
        return false;
    }

    public boolean isManagedProfile() {
        return false;
    }

    public boolean isUserRunning(android.os.UserHandle a0) {
        return false;
    }

    public boolean isUserRunningOrStopping(android.os.UserHandle a0) {
        return false;
    }

    public boolean isUserForeground() {
        return true;
    }

    public boolean isUserUnlocked() {
        return true;
    }

    public boolean isUserUnlocked(android.os.UserHandle a0) {
        return a0 == null || a0.getIdentifier() == 0;
    }

    public android.os.Bundle getUserRestrictions() {
        return new android.os.Bundle();
    }

    public android.os.Bundle getUserRestrictions(android.os.UserHandle a0) {
        return new android.os.Bundle();
    }

    public void setUserRestrictions(android.os.Bundle a0) {
    }

    public void setUserRestrictions(android.os.Bundle a0, android.os.UserHandle a1) {
    }

    public void setUserRestriction(java.lang.String a0, boolean a1) {
    }

    public boolean hasUserRestriction(java.lang.String a0) {
        return false;
    }

    public long getSerialNumberForUser(android.os.UserHandle a0) {
        return 0L;
    }

    public android.os.UserHandle getUserForSerialNumber(long a0) {
        return null;
    }

    public static android.content.Intent createUserCreationIntent(java.lang.String a0, java.lang.String a1, java.lang.String a2, android.os.PersistableBundle a3) {
        return null;
    }

    public int getUserCount() {
        return 0;
    }

    public java.util.List getUserProfiles() {
        return null;
    }

    public boolean requestQuietModeEnabled(boolean a0, android.os.UserHandle a1) {
        return false;
    }

    public boolean requestQuietModeEnabled(boolean a0, android.os.UserHandle a1, int a2) {
        return false;
    }

    public boolean isQuietModeEnabled(android.os.UserHandle a0) {
        return false;
    }

    public android.os.Bundle getApplicationRestrictions(java.lang.String a0) {
        return null;
    }

    public boolean setRestrictionsChallenge(java.lang.String a0) {
        return false;
    }

    public long getUserCreationTime(android.os.UserHandle a0) {
        return 0L;
    }

    public class UserOperationException extends java.lang.RuntimeException {

        public UserOperationException() {
        }

        public int getUserOperationResult() {
            return 0;
        }
    }
}
