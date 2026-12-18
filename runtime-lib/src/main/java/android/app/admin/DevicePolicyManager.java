package android.app.admin;

/**
 * Guest 侧 android.app.admin.DevicePolicyManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DevicePolicyManager {

    public static final java.lang.String ACTION_ADD_DEVICE_ADMIN = "android.app.action.ADD_DEVICE_ADMIN";
    public static final java.lang.String ACTION_ADMIN_POLICY_COMPLIANCE = "android.app.action.ADMIN_POLICY_COMPLIANCE";
    public static final java.lang.String ACTION_APPLICATION_DELEGATION_SCOPES_CHANGED = "android.app.action.APPLICATION_DELEGATION_SCOPES_CHANGED";
    public static final java.lang.String ACTION_CHECK_POLICY_COMPLIANCE = "android.app.action.CHECK_POLICY_COMPLIANCE";
    public static final java.lang.String ACTION_DEVICE_ADMIN_SERVICE = "android.app.action.DEVICE_ADMIN_SERVICE";
    public static final java.lang.String ACTION_DEVICE_FINANCING_STATE_CHANGED = "android.app.admin.action.DEVICE_FINANCING_STATE_CHANGED";
    public static final java.lang.String ACTION_DEVICE_OWNER_CHANGED = "android.app.action.DEVICE_OWNER_CHANGED";
    public static final java.lang.String ACTION_DEVICE_POLICY_RESOURCE_UPDATED = "android.app.action.DEVICE_POLICY_RESOURCE_UPDATED";
    public static final java.lang.String ACTION_GET_PROVISIONING_MODE = "android.app.action.GET_PROVISIONING_MODE";
    public static final java.lang.String ACTION_MANAGED_PROFILE_PROVISIONED = "android.app.action.MANAGED_PROFILE_PROVISIONED";
    public static final java.lang.String ACTION_PROFILE_OWNER_CHANGED = "android.app.action.PROFILE_OWNER_CHANGED";
    public static final java.lang.String ACTION_PROVISIONING_SUCCESSFUL = "android.app.action.PROVISIONING_SUCCESSFUL";
    public static final java.lang.String ACTION_PROVISION_MANAGED_DEVICE = "android.app.action.PROVISION_MANAGED_DEVICE";
    public static final java.lang.String ACTION_PROVISION_MANAGED_PROFILE = "android.app.action.PROVISION_MANAGED_PROFILE";
    public static final java.lang.String ACTION_SET_NEW_PARENT_PROFILE_PASSWORD = "android.app.action.SET_NEW_PARENT_PROFILE_PASSWORD";
    public static final java.lang.String ACTION_SET_NEW_PASSWORD = "android.app.action.SET_NEW_PASSWORD";
    public static final java.lang.String ACTION_START_ENCRYPTION = "android.app.action.START_ENCRYPTION";
    public static final java.lang.String ACTION_SYSTEM_UPDATE_POLICY_CHANGED = "android.app.action.SYSTEM_UPDATE_POLICY_CHANGED";
    public static final int CONTENT_PROTECTION_DISABLED = 1;
    public static final int CONTENT_PROTECTION_ENABLED = 2;
    public static final int CONTENT_PROTECTION_NOT_CONTROLLED_BY_POLICY = 0;
    public static final java.lang.String DELEGATION_APP_RESTRICTIONS = "delegation-app-restrictions";
    public static final java.lang.String DELEGATION_BLOCK_UNINSTALL = "delegation-block-uninstall";
    public static final java.lang.String DELEGATION_CERT_INSTALL = "delegation-cert-install";
    public static final java.lang.String DELEGATION_CERT_SELECTION = "delegation-cert-selection";
    public static final java.lang.String DELEGATION_ENABLE_SYSTEM_APP = "delegation-enable-system-app";
    public static final java.lang.String DELEGATION_INSTALL_EXISTING_PACKAGE = "delegation-install-existing-package";
    public static final java.lang.String DELEGATION_KEEP_UNINSTALLED_PACKAGES = "delegation-keep-uninstalled-packages";
    public static final java.lang.String DELEGATION_NETWORK_LOGGING = "delegation-network-logging";
    public static final java.lang.String DELEGATION_PACKAGE_ACCESS = "delegation-package-access";
    public static final java.lang.String DELEGATION_PERMISSION_GRANT = "delegation-permission-grant";
    public static final java.lang.String DELEGATION_SECURITY_LOGGING = "delegation-security-logging";
    public static final int ENCRYPTION_STATUS_ACTIVATING = 2;
    public static final int ENCRYPTION_STATUS_ACTIVE = 3;
    public static final int ENCRYPTION_STATUS_ACTIVE_DEFAULT_KEY = 4;
    public static final int ENCRYPTION_STATUS_ACTIVE_PER_USER = 5;
    public static final int ENCRYPTION_STATUS_INACTIVE = 1;
    public static final int ENCRYPTION_STATUS_UNSUPPORTED = 0;
    public static final java.lang.String EXTRA_ADD_EXPLANATION = "android.app.extra.ADD_EXPLANATION";
    public static final java.lang.String EXTRA_DELEGATION_SCOPES = "android.app.extra.DELEGATION_SCOPES";
    public static final java.lang.String EXTRA_DEVICE_ADMIN = "android.app.extra.DEVICE_ADMIN";
    public static final java.lang.String EXTRA_DEVICE_PASSWORD_REQUIREMENT_ONLY = "android.app.extra.DEVICE_PASSWORD_REQUIREMENT_ONLY";
    public static final java.lang.String EXTRA_PASSWORD_COMPLEXITY = "android.app.extra.PASSWORD_COMPLEXITY";
    public static final java.lang.String EXTRA_PROVISIONING_ACCOUNT_TO_MIGRATE = "android.app.extra.PROVISIONING_ACCOUNT_TO_MIGRATE";
    public static final java.lang.String EXTRA_PROVISIONING_ADMIN_EXTRAS_BUNDLE = "android.app.extra.PROVISIONING_ADMIN_EXTRAS_BUNDLE";
    public static final java.lang.String EXTRA_PROVISIONING_ALLOWED_PROVISIONING_MODES = "android.app.extra.PROVISIONING_ALLOWED_PROVISIONING_MODES";
    public static final java.lang.String EXTRA_PROVISIONING_ALLOW_OFFLINE = "android.app.extra.PROVISIONING_ALLOW_OFFLINE";
    public static final java.lang.String EXTRA_PROVISIONING_DEVICE_ADMIN_COMPONENT_NAME = "android.app.extra.PROVISIONING_DEVICE_ADMIN_COMPONENT_NAME";
    public static final java.lang.String EXTRA_PROVISIONING_DEVICE_ADMIN_MINIMUM_VERSION_CODE = "android.app.extra.PROVISIONING_DEVICE_ADMIN_MINIMUM_VERSION_CODE";
    public static final java.lang.String EXTRA_PROVISIONING_DEVICE_ADMIN_PACKAGE_CHECKSUM = "android.app.extra.PROVISIONING_DEVICE_ADMIN_PACKAGE_CHECKSUM";
    public static final java.lang.String EXTRA_PROVISIONING_DEVICE_ADMIN_PACKAGE_DOWNLOAD_COOKIE_HEADER = "android.app.extra.PROVISIONING_DEVICE_ADMIN_PACKAGE_DOWNLOAD_COOKIE_HEADER";
    public static final java.lang.String EXTRA_PROVISIONING_DEVICE_ADMIN_PACKAGE_DOWNLOAD_LOCATION = "android.app.extra.PROVISIONING_DEVICE_ADMIN_PACKAGE_DOWNLOAD_LOCATION";
    public static final java.lang.String EXTRA_PROVISIONING_DEVICE_ADMIN_PACKAGE_NAME = "android.app.extra.PROVISIONING_DEVICE_ADMIN_PACKAGE_NAME";
    public static final java.lang.String EXTRA_PROVISIONING_DEVICE_ADMIN_SIGNATURE_CHECKSUM = "android.app.extra.PROVISIONING_DEVICE_ADMIN_SIGNATURE_CHECKSUM";
    public static final java.lang.String EXTRA_PROVISIONING_DISCLAIMERS = "android.app.extra.PROVISIONING_DISCLAIMERS";
    public static final java.lang.String EXTRA_PROVISIONING_DISCLAIMER_CONTENT = "android.app.extra.PROVISIONING_DISCLAIMER_CONTENT";
    public static final java.lang.String EXTRA_PROVISIONING_DISCLAIMER_HEADER = "android.app.extra.PROVISIONING_DISCLAIMER_HEADER";
    public static final java.lang.String EXTRA_PROVISIONING_EMAIL_ADDRESS = "android.app.extra.PROVISIONING_EMAIL_ADDRESS";
    public static final java.lang.String EXTRA_PROVISIONING_IMEI = "android.app.extra.PROVISIONING_IMEI";
    public static final java.lang.String EXTRA_PROVISIONING_KEEP_ACCOUNT_ON_MIGRATION = "android.app.extra.PROVISIONING_KEEP_ACCOUNT_ON_MIGRATION";
    public static final java.lang.String EXTRA_PROVISIONING_KEEP_SCREEN_ON = "android.app.extra.PROVISIONING_KEEP_SCREEN_ON";
    public static final java.lang.String EXTRA_PROVISIONING_LEAVE_ALL_SYSTEM_APPS_ENABLED = "android.app.extra.PROVISIONING_LEAVE_ALL_SYSTEM_APPS_ENABLED";
    public static final java.lang.String EXTRA_PROVISIONING_LOCALE = "android.app.extra.PROVISIONING_LOCALE";
    public static final java.lang.String EXTRA_PROVISIONING_LOCAL_TIME = "android.app.extra.PROVISIONING_LOCAL_TIME";
    public static final java.lang.String EXTRA_PROVISIONING_LOGO_URI = "android.app.extra.PROVISIONING_LOGO_URI";
    public static final java.lang.String EXTRA_PROVISIONING_MAIN_COLOR = "android.app.extra.PROVISIONING_MAIN_COLOR";
    public static final java.lang.String EXTRA_PROVISIONING_MODE = "android.app.extra.PROVISIONING_MODE";
    public static final java.lang.String EXTRA_PROVISIONING_SENSORS_PERMISSION_GRANT_OPT_OUT = "android.app.extra.PROVISIONING_SENSORS_PERMISSION_GRANT_OPT_OUT";
    public static final java.lang.String EXTRA_PROVISIONING_SERIAL_NUMBER = "android.app.extra.PROVISIONING_SERIAL_NUMBER";
    public static final java.lang.String EXTRA_PROVISIONING_SHOULD_LAUNCH_RESULT_INTENT = "android.app.extra.PROVISIONING_SHOULD_LAUNCH_RESULT_INTENT";
    public static final java.lang.String EXTRA_PROVISIONING_SKIP_EDUCATION_SCREENS = "android.app.extra.PROVISIONING_SKIP_EDUCATION_SCREENS";
    public static final java.lang.String EXTRA_PROVISIONING_SKIP_ENCRYPTION = "android.app.extra.PROVISIONING_SKIP_ENCRYPTION";
    public static final java.lang.String EXTRA_PROVISIONING_SKIP_USER_CONSENT = "android.app.extra.PROVISIONING_SKIP_USER_CONSENT";
    public static final java.lang.String EXTRA_PROVISIONING_TIME_ZONE = "android.app.extra.PROVISIONING_TIME_ZONE";
    public static final java.lang.String EXTRA_PROVISIONING_USE_MOBILE_DATA = "android.app.extra.PROVISIONING_USE_MOBILE_DATA";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_ANONYMOUS_IDENTITY = "android.app.extra.PROVISIONING_WIFI_ANONYMOUS_IDENTITY";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_CA_CERTIFICATE = "android.app.extra.PROVISIONING_WIFI_CA_CERTIFICATE";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_DOMAIN = "android.app.extra.PROVISIONING_WIFI_DOMAIN";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_EAP_METHOD = "android.app.extra.PROVISIONING_WIFI_EAP_METHOD";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_HIDDEN = "android.app.extra.PROVISIONING_WIFI_HIDDEN";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_IDENTITY = "android.app.extra.PROVISIONING_WIFI_IDENTITY";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_PAC_URL = "android.app.extra.PROVISIONING_WIFI_PAC_URL";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_PASSWORD = "android.app.extra.PROVISIONING_WIFI_PASSWORD";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_PHASE2_AUTH = "android.app.extra.PROVISIONING_WIFI_PHASE2_AUTH";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_PROXY_BYPASS = "android.app.extra.PROVISIONING_WIFI_PROXY_BYPASS";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_PROXY_HOST = "android.app.extra.PROVISIONING_WIFI_PROXY_HOST";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_PROXY_PORT = "android.app.extra.PROVISIONING_WIFI_PROXY_PORT";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_SECURITY_TYPE = "android.app.extra.PROVISIONING_WIFI_SECURITY_TYPE";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_SSID = "android.app.extra.PROVISIONING_WIFI_SSID";
    public static final java.lang.String EXTRA_PROVISIONING_WIFI_USER_CERTIFICATE = "android.app.extra.PROVISIONING_WIFI_USER_CERTIFICATE";
    public static final java.lang.String EXTRA_RESOURCE_IDS = "android.app.extra.RESOURCE_IDS";
    public static final java.lang.String EXTRA_RESOURCE_TYPE = "android.app.extra.RESOURCE_TYPE";
    public static final int EXTRA_RESOURCE_TYPE_DRAWABLE = 1;
    public static final int EXTRA_RESOURCE_TYPE_STRING = 2;
    public static final java.lang.String EXTRA_RESULT_LAUNCH_INTENT = "android.app.extra.RESULT_LAUNCH_INTENT";
    public static final int FLAG_EVICT_CREDENTIAL_ENCRYPTION_KEY = 1;
    public static final int FLAG_MANAGED_CAN_ACCESS_PARENT = 2;
    public static final int FLAG_PARENT_CAN_ACCESS_MANAGED = 1;
    public static final int ID_TYPE_BASE_INFO = 1;
    public static final int ID_TYPE_IMEI = 4;
    public static final int ID_TYPE_INDIVIDUAL_ATTESTATION = 16;
    public static final int ID_TYPE_MEID = 8;
    public static final int ID_TYPE_SERIAL = 2;
    public static final int INSTALLKEY_REQUEST_CREDENTIALS_ACCESS = 1;
    public static final int INSTALLKEY_SET_USER_SELECTABLE = 2;
    public static final int KEYGUARD_DISABLE_BIOMETRICS = 416;
    public static final int KEYGUARD_DISABLE_FACE = 128;
    public static final int KEYGUARD_DISABLE_FEATURES_ALL = 2147483647;
    public static final int KEYGUARD_DISABLE_FEATURES_NONE = 0;
    public static final int KEYGUARD_DISABLE_FINGERPRINT = 32;
    public static final int KEYGUARD_DISABLE_IRIS = 256;
    public static final int KEYGUARD_DISABLE_REMOTE_INPUT = 64;
    public static final int KEYGUARD_DISABLE_SECURE_CAMERA = 2;
    public static final int KEYGUARD_DISABLE_SECURE_NOTIFICATIONS = 4;
    public static final int KEYGUARD_DISABLE_SHORTCUTS_ALL = 512;
    public static final int KEYGUARD_DISABLE_TRUST_AGENTS = 16;
    public static final int KEYGUARD_DISABLE_UNREDACTED_NOTIFICATIONS = 8;
    public static final int KEYGUARD_DISABLE_WIDGETS_ALL = 1;
    public static final int LEAVE_ALL_SYSTEM_APPS_ENABLED = 16;
    public static final int LOCK_TASK_FEATURE_BLOCK_ACTIVITY_START_IN_TASK = 64;
    public static final int LOCK_TASK_FEATURE_GLOBAL_ACTIONS = 16;
    public static final int LOCK_TASK_FEATURE_HOME = 4;
    public static final int LOCK_TASK_FEATURE_KEYGUARD = 32;
    public static final int LOCK_TASK_FEATURE_NONE = 0;
    public static final int LOCK_TASK_FEATURE_NOTIFICATIONS = 2;
    public static final int LOCK_TASK_FEATURE_OVERVIEW = 8;
    public static final int LOCK_TASK_FEATURE_SYSTEM_INFO = 1;
    public static final int MAKE_USER_EPHEMERAL = 2;
    public static final java.lang.String MIME_TYPE_PROVISIONING_NFC = "application/com.android.managedprovisioning";
    public static final int MTE_DISABLED = 2;
    public static final int MTE_ENABLED = 1;
    public static final int MTE_NOT_CONTROLLED_BY_POLICY = 0;
    public static final int NEARBY_STREAMING_DISABLED = 1;
    public static final int NEARBY_STREAMING_ENABLED = 2;
    public static final int NEARBY_STREAMING_NOT_CONTROLLED_BY_POLICY = 0;
    public static final int NEARBY_STREAMING_SAME_MANAGED_ACCOUNT_ONLY = 3;
    public static final int OPERATION_SAFETY_REASON_DRIVING_DISTRACTION = 1;
    public static final int PASSWORD_COMPLEXITY_HIGH = 327680;
    public static final int PASSWORD_COMPLEXITY_LOW = 65536;
    public static final int PASSWORD_COMPLEXITY_MEDIUM = 196608;
    public static final int PASSWORD_COMPLEXITY_NONE = 0;
    public static final int PASSWORD_QUALITY_ALPHABETIC = 262144;
    public static final int PASSWORD_QUALITY_ALPHANUMERIC = 327680;
    public static final int PASSWORD_QUALITY_BIOMETRIC_WEAK = 32768;
    public static final int PASSWORD_QUALITY_COMPLEX = 393216;
    public static final int PASSWORD_QUALITY_NUMERIC = 131072;
    public static final int PASSWORD_QUALITY_NUMERIC_COMPLEX = 196608;
    public static final int PASSWORD_QUALITY_SOMETHING = 65536;
    public static final int PASSWORD_QUALITY_UNSPECIFIED = 0;
    public static final int PERMISSION_GRANT_STATE_DEFAULT = 0;
    public static final int PERMISSION_GRANT_STATE_DENIED = 2;
    public static final int PERMISSION_GRANT_STATE_GRANTED = 1;
    public static final int PERMISSION_POLICY_AUTO_DENY = 2;
    public static final int PERMISSION_POLICY_AUTO_GRANT = 1;
    public static final int PERMISSION_POLICY_PROMPT = 0;
    public static final int PERSONAL_APPS_NOT_SUSPENDED = 0;
    public static final int PERSONAL_APPS_SUSPENDED_EXPLICITLY = 1;
    public static final int PERSONAL_APPS_SUSPENDED_PROFILE_TIMEOUT = 2;
    public static final java.lang.String POLICY_DISABLE_CAMERA = "policy_disable_camera";
    public static final java.lang.String POLICY_DISABLE_SCREEN_CAPTURE = "policy_disable_screen_capture";
    public static final int PRIVATE_DNS_MODE_OFF = 1;
    public static final int PRIVATE_DNS_MODE_OPPORTUNISTIC = 2;
    public static final int PRIVATE_DNS_MODE_PROVIDER_HOSTNAME = 3;
    public static final int PRIVATE_DNS_MODE_UNKNOWN = 0;
    public static final int PRIVATE_DNS_SET_ERROR_FAILURE_SETTING = 2;
    public static final int PRIVATE_DNS_SET_ERROR_HOST_NOT_SERVING = 1;
    public static final int PRIVATE_DNS_SET_NO_ERROR = 0;
    public static final int PROVISIONING_MODE_FULLY_MANAGED_DEVICE = 1;
    public static final int PROVISIONING_MODE_MANAGED_PROFILE = 2;
    public static final int PROVISIONING_MODE_MANAGED_PROFILE_ON_PERSONAL_DEVICE = 3;
    public static final int RESET_PASSWORD_DO_NOT_ASK_CREDENTIALS_ON_BOOT = 2;
    public static final int RESET_PASSWORD_REQUIRE_ENTRY = 1;
    public static final int SKIP_SETUP_WIZARD = 1;
    public static final int WIFI_SECURITY_ENTERPRISE_192 = 3;
    public static final int WIFI_SECURITY_ENTERPRISE_EAP = 2;
    public static final int WIFI_SECURITY_OPEN = 0;
    public static final int WIFI_SECURITY_PERSONAL = 1;
    public static final int WIPE_EUICC = 4;
    public static final int WIPE_EXTERNAL_STORAGE = 1;
    public static final int WIPE_RESET_PROTECTION_DATA = 2;
    public static final int WIPE_SILENTLY = 8;

    public DevicePolicyManager() {
    }

    public void setMtePolicy(int a0) {
    }

    public int getMtePolicy() {
        return 0;
    }

    public static boolean isMtePolicyEnforced() {
        return false;
    }

    public void setContentProtectionPolicy(android.content.ComponentName a0, int a1) {
    }

    public int getContentProtectionPolicy(android.content.ComponentName a0) {
        return 0;
    }

    public boolean isSafeOperation(int a0) {
        return false;
    }

    public boolean isAdminActive(android.content.ComponentName a0) {
        return false;
    }

    public java.util.List getActiveAdmins() {
        return null;
    }

    public void removeActiveAdmin(android.content.ComponentName a0) {
    }

    public boolean hasGrantedPolicy(android.content.ComponentName a0, int a1) {
        return false;
    }

    public void setPasswordQuality(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordQuality(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordMinimumLength(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordMinimumLength(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordMinimumUpperCase(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordMinimumUpperCase(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordMinimumLowerCase(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordMinimumLowerCase(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordMinimumLetters(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordMinimumLetters(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordMinimumNumeric(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordMinimumNumeric(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordMinimumSymbols(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordMinimumSymbols(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordMinimumNonLetter(android.content.ComponentName a0, int a1) {
    }

    public int getPasswordMinimumNonLetter(android.content.ComponentName a0) {
        return 0;
    }

    public void setPasswordHistoryLength(android.content.ComponentName a0, int a1) {
    }

    public void setPasswordExpirationTimeout(android.content.ComponentName a0, long a1) {
    }

    public long getPasswordExpirationTimeout(android.content.ComponentName a0) {
        return 0L;
    }

    public long getPasswordExpiration(android.content.ComponentName a0) {
        return 0L;
    }

    public int getPasswordHistoryLength(android.content.ComponentName a0) {
        return 0;
    }

    public int getPasswordMaximumLength(int a0) {
        return 0;
    }

    public boolean isActivePasswordSufficient() {
        return false;
    }

    public boolean isActivePasswordSufficientForDeviceRequirement() {
        return false;
    }

    public int getPasswordComplexity() {
        return 0;
    }

    public void setRequiredPasswordComplexity(int a0) {
    }

    public int getRequiredPasswordComplexity() {
        return 0;
    }

    public boolean isUsingUnifiedPassword(android.content.ComponentName a0) {
        return false;
    }

    public int getCurrentFailedPasswordAttempts() {
        return 0;
    }

    public void setMaximumFailedPasswordsForWipe(android.content.ComponentName a0, int a1) {
    }

    public int getMaximumFailedPasswordsForWipe(android.content.ComponentName a0) {
        return 0;
    }

    public boolean resetPassword(java.lang.String a0, int a1) {
        return false;
    }

    public boolean setResetPasswordToken(android.content.ComponentName a0, byte[] a1) {
        return false;
    }

    public boolean clearResetPasswordToken(android.content.ComponentName a0) {
        return false;
    }

    public boolean isResetPasswordTokenActive(android.content.ComponentName a0) {
        return false;
    }

    public boolean resetPasswordWithToken(android.content.ComponentName a0, java.lang.String a1, byte[] a2, int a3) {
        return false;
    }

    public void setMaximumTimeToLock(android.content.ComponentName a0, long a1) {
    }

    public long getMaximumTimeToLock(android.content.ComponentName a0) {
        return 0L;
    }

    public void setRequiredStrongAuthTimeout(android.content.ComponentName a0, long a1) {
    }

    public long getRequiredStrongAuthTimeout(android.content.ComponentName a0) {
        return 0L;
    }

    public void lockNow() {
    }

    public void lockNow(int a0) {
    }

    public void wipeData(int a0) {
    }

    public void wipeData(int a0, java.lang.CharSequence a1) {
    }

    public void wipeDevice(int a0) {
    }

    public void setFactoryResetProtectionPolicy(android.content.ComponentName a0, android.app.admin.FactoryResetProtectionPolicy a1) {
    }

    public android.app.admin.FactoryResetProtectionPolicy getFactoryResetProtectionPolicy(android.content.ComponentName a0) {
        return null;
    }

    public void setRecommendedGlobalProxy(android.content.ComponentName a0, android.net.ProxyInfo a1) {
    }

    public int setStorageEncryption(android.content.ComponentName a0, boolean a1) {
        return 0;
    }

    public boolean getStorageEncryption(android.content.ComponentName a0) {
        return false;
    }

    public int getStorageEncryptionStatus() {
        return 0;
    }

    public boolean installCaCert(android.content.ComponentName a0, byte[] a1) {
        return false;
    }

    public void uninstallCaCert(android.content.ComponentName a0, byte[] a1) {
    }

    public java.util.List getInstalledCaCerts(android.content.ComponentName a0) {
        return null;
    }

    public void uninstallAllUserCaCerts(android.content.ComponentName a0) {
    }

    public boolean hasCaCertInstalled(android.content.ComponentName a0, byte[] a1) {
        return false;
    }

    public boolean installKeyPair(android.content.ComponentName a0, java.security.PrivateKey a1, java.security.cert.Certificate a2, java.lang.String a3) {
        return false;
    }

    public boolean installKeyPair(android.content.ComponentName a0, java.security.PrivateKey a1, java.security.cert.Certificate[] a2, java.lang.String a3, boolean a4) {
        return false;
    }

    public boolean installKeyPair(android.content.ComponentName a0, java.security.PrivateKey a1, java.security.cert.Certificate[] a2, java.lang.String a3, int a4) {
        return false;
    }

    public boolean removeKeyPair(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public boolean hasKeyPair(java.lang.String a0) {
        return false;
    }

    public android.security.AttestedKeyPair generateKeyPair(android.content.ComponentName a0, java.lang.String a1, android.security.keystore.KeyGenParameterSpec a2, int a3) {
        return null;
    }

    public boolean grantKeyPairToApp(android.content.ComponentName a0, java.lang.String a1, java.lang.String a2) {
        return false;
    }

    public java.util.Map getKeyPairGrants(java.lang.String a0) {
        return null;
    }

    public boolean revokeKeyPairFromApp(android.content.ComponentName a0, java.lang.String a1, java.lang.String a2) {
        return false;
    }

    public boolean grantKeyPairToWifiAuth(java.lang.String a0) {
        return false;
    }

    public boolean revokeKeyPairFromWifiAuth(java.lang.String a0) {
        return false;
    }

    public boolean isKeyPairGrantedToWifiAuth(java.lang.String a0) {
        return false;
    }

    public boolean isDeviceIdAttestationSupported() {
        return false;
    }

    public boolean isUniqueDeviceAttestationSupported() {
        return false;
    }

    public boolean setKeyPairCertificate(android.content.ComponentName a0, java.lang.String a1, java.util.List a2, boolean a3) {
        return false;
    }

    public void setCertInstallerPackage(android.content.ComponentName a0, java.lang.String a1) {
    }

    public java.lang.String getCertInstallerPackage(android.content.ComponentName a0) {
        return null;
    }

    public void setDelegatedScopes(android.content.ComponentName a0, java.lang.String a1, java.util.List a2) {
    }

    public java.util.List getDelegatedScopes(android.content.ComponentName a0, java.lang.String a1) {
        return null;
    }

    public java.util.List getDelegatePackages(android.content.ComponentName a0, java.lang.String a1) {
        return null;
    }

    public void setAlwaysOnVpnPackage(android.content.ComponentName a0, java.lang.String a1, boolean a2) {
    }

    public void setAlwaysOnVpnPackage(android.content.ComponentName a0, java.lang.String a1, boolean a2, java.util.Set a3) {
    }

    public boolean isAlwaysOnVpnLockdownEnabled(android.content.ComponentName a0) {
        return false;
    }

    public java.util.Set getAlwaysOnVpnLockdownWhitelist(android.content.ComponentName a0) {
        return null;
    }

    public java.lang.String getAlwaysOnVpnPackage(android.content.ComponentName a0) {
        return null;
    }

    public void setCameraDisabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getCameraDisabled(android.content.ComponentName a0) {
        return false;
    }

    public boolean requestBugreport(android.content.ComponentName a0) {
        return false;
    }

    public void setScreenCaptureDisabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getScreenCaptureDisabled(android.content.ComponentName a0) {
        return false;
    }

    public void setNearbyNotificationStreamingPolicy(int a0) {
    }

    public int getNearbyNotificationStreamingPolicy() {
        return 0;
    }

    public void setNearbyAppStreamingPolicy(int a0) {
    }

    public int getNearbyAppStreamingPolicy() {
        return 0;
    }

    public void setAutoTimeRequired(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getAutoTimeRequired() {
        return false;
    }

    public void setAutoTimeEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getAutoTimeEnabled(android.content.ComponentName a0) {
        return false;
    }

    public void setAutoTimeZoneEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getAutoTimeZoneEnabled(android.content.ComponentName a0) {
        return false;
    }

    public void setKeyguardDisabledFeatures(android.content.ComponentName a0, int a1) {
    }

    public int getKeyguardDisabledFeatures(android.content.ComponentName a0) {
        return 0;
    }

    public boolean isDeviceOwnerApp(java.lang.String a0) {
        return false;
    }

    public void clearDeviceOwnerApp(java.lang.String a0) {
    }

    public void clearProfileOwner(android.content.ComponentName a0) {
    }

    public void setDeviceOwnerLockScreenInfo(android.content.ComponentName a0, java.lang.CharSequence a1) {
    }

    public java.lang.CharSequence getDeviceOwnerLockScreenInfo() {
        return null;
    }

    public java.lang.String[] setPackagesSuspended(android.content.ComponentName a0, java.lang.String[] a1, boolean a2) {
        return null;
    }

    public boolean isPackageSuspended(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public void setProfileEnabled(android.content.ComponentName a0) {
    }

    public void setProfileName(android.content.ComponentName a0, java.lang.String a1) {
    }

    public boolean isProfileOwnerApp(java.lang.String a0) {
        return false;
    }

    public boolean isOrganizationOwnedDeviceWithManagedProfile() {
        return false;
    }

    public void addPersistentPreferredActivity(android.content.ComponentName a0, android.content.IntentFilter a1, android.content.ComponentName a2) {
    }

    public void clearPackagePersistentPreferredActivities(android.content.ComponentName a0, java.lang.String a1) {
    }

    public void setDefaultSmsApplication(android.content.ComponentName a0, java.lang.String a1) {
    }

    public void setDefaultDialerApplication(java.lang.String a0) {
    }

    public void setApplicationRestrictionsManagingPackage(android.content.ComponentName a0, java.lang.String a1) {
    }

    public java.lang.String getApplicationRestrictionsManagingPackage(android.content.ComponentName a0) {
        return null;
    }

    public boolean isCallerApplicationRestrictionsManagingPackage() {
        return false;
    }

    public void setApplicationRestrictions(android.content.ComponentName a0, java.lang.String a1, android.os.Bundle a2) {
    }

    public void setTrustAgentConfiguration(android.content.ComponentName a0, android.content.ComponentName a1, android.os.PersistableBundle a2) {
    }

    public java.util.List getTrustAgentConfiguration(android.content.ComponentName a0, android.content.ComponentName a1) {
        return null;
    }

    public void setCrossProfileCallerIdDisabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getCrossProfileCallerIdDisabled(android.content.ComponentName a0) {
        return false;
    }

    public void setCredentialManagerPolicy(android.app.admin.PackagePolicy a0) {
    }

    public android.app.admin.PackagePolicy getCredentialManagerPolicy() {
        return null;
    }

    public void setManagedProfileCallerIdAccessPolicy(android.app.admin.PackagePolicy a0) {
    }

    public android.app.admin.PackagePolicy getManagedProfileCallerIdAccessPolicy() {
        return null;
    }

    public void setManagedProfileContactsAccessPolicy(android.app.admin.PackagePolicy a0) {
    }

    public android.app.admin.PackagePolicy getManagedProfileContactsAccessPolicy() {
        return null;
    }

    public void setCrossProfileContactsSearchDisabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getCrossProfileContactsSearchDisabled(android.content.ComponentName a0) {
        return false;
    }

    public void setBluetoothContactSharingDisabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean getBluetoothContactSharingDisabled(android.content.ComponentName a0) {
        return false;
    }

    public void addCrossProfileIntentFilter(android.content.ComponentName a0, android.content.IntentFilter a1, int a2) {
    }

    public void clearCrossProfileIntentFilters(android.content.ComponentName a0) {
    }

    public boolean setPermittedAccessibilityServices(android.content.ComponentName a0, java.util.List a1) {
        return false;
    }

    public java.util.List getPermittedAccessibilityServices(android.content.ComponentName a0) {
        return null;
    }

    public boolean setPermittedInputMethods(android.content.ComponentName a0, java.util.List a1) {
        return false;
    }

    public java.util.List getPermittedInputMethods(android.content.ComponentName a0) {
        return null;
    }

    public boolean setPermittedCrossProfileNotificationListeners(android.content.ComponentName a0, java.util.List a1) {
        return false;
    }

    public java.util.List getPermittedCrossProfileNotificationListeners(android.content.ComponentName a0) {
        return null;
    }

    public java.util.List getKeepUninstalledPackages(android.content.ComponentName a0) {
        return null;
    }

    public void setKeepUninstalledPackages(android.content.ComponentName a0, java.util.List a1) {
    }

    public android.os.UserHandle createAndManageUser(android.content.ComponentName a0, java.lang.String a1, android.content.ComponentName a2, android.os.PersistableBundle a3, int a4) {
        return null;
    }

    public boolean removeUser(android.content.ComponentName a0, android.os.UserHandle a1) {
        return false;
    }

    public boolean switchUser(android.content.ComponentName a0, android.os.UserHandle a1) {
        return false;
    }

    public int startUserInBackground(android.content.ComponentName a0, android.os.UserHandle a1) {
        return 0;
    }

    public int stopUser(android.content.ComponentName a0, android.os.UserHandle a1) {
        return 0;
    }

    public int logoutUser(android.content.ComponentName a0) {
        return 0;
    }

    public void setManagedSubscriptionsPolicy(android.app.admin.ManagedSubscriptionsPolicy a0) {
    }

    public android.app.admin.ManagedSubscriptionsPolicy getManagedSubscriptionsPolicy() {
        return null;
    }

    public java.util.List getSecondaryUsers(android.content.ComponentName a0) {
        return null;
    }

    public boolean isEphemeralUser(android.content.ComponentName a0) {
        return false;
    }

    public android.os.Bundle getApplicationRestrictions(android.content.ComponentName a0, java.lang.String a1) {
        return null;
    }

    public void addUserRestriction(android.content.ComponentName a0, java.lang.String a1) {
    }

    public void addUserRestrictionGlobally(java.lang.String a0) {
    }

    public void clearUserRestriction(android.content.ComponentName a0, java.lang.String a1) {
    }

    public android.os.Bundle getUserRestrictions(android.content.ComponentName a0) {
        return null;
    }

    public android.os.Bundle getUserRestrictionsGlobally() {
        return null;
    }

    public android.content.Intent createAdminSupportIntent(java.lang.String a0) {
        return null;
    }

    public boolean setApplicationHidden(android.content.ComponentName a0, java.lang.String a1, boolean a2) {
        return false;
    }

    public boolean isApplicationHidden(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public void enableSystemApp(android.content.ComponentName a0, java.lang.String a1) {
    }

    public int enableSystemApp(android.content.ComponentName a0, android.content.Intent a1) {
        return 0;
    }

    public boolean installExistingPackage(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public void setAccountManagementDisabled(android.content.ComponentName a0, java.lang.String a1, boolean a2) {
    }

    public java.lang.String[] getAccountTypesWithManagementDisabled() {
        return null;
    }

    public void setLockTaskPackages(android.content.ComponentName a0, java.lang.String[] a1) {
    }

    public java.lang.String[] getLockTaskPackages(android.content.ComponentName a0) {
        return null;
    }

    public boolean isLockTaskPermitted(java.lang.String a0) {
        return false;
    }

    public void setLockTaskFeatures(android.content.ComponentName a0, int a1) {
    }

    public int getLockTaskFeatures(android.content.ComponentName a0) {
        return 0;
    }

    public void setPreferentialNetworkServiceEnabled(boolean a0) {
    }

    public boolean isPreferentialNetworkServiceEnabled() {
        return false;
    }

    public void setPreferentialNetworkServiceConfigs(java.util.List a0) {
    }

    public java.util.List getPreferentialNetworkServiceConfigs() {
        return null;
    }

    public void setGlobalSetting(android.content.ComponentName a0, java.lang.String a1, java.lang.String a2) {
    }

    public void setSystemSetting(android.content.ComponentName a0, java.lang.String a1, java.lang.String a2) {
    }

    public void setConfiguredNetworksLockdownState(android.content.ComponentName a0, boolean a1) {
    }

    public boolean hasLockdownAdminConfiguredNetworks(android.content.ComponentName a0) {
        return false;
    }

    public boolean setTime(android.content.ComponentName a0, long a1) {
        return false;
    }

    public boolean setTimeZone(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public void setLocationEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public void setSecureSetting(android.content.ComponentName a0, java.lang.String a1, java.lang.String a2) {
    }

    public void setRestrictionsProvider(android.content.ComponentName a0, android.content.ComponentName a1) {
    }

    public void setMasterVolumeMuted(android.content.ComponentName a0, boolean a1) {
    }

    public boolean isMasterVolumeMuted(android.content.ComponentName a0) {
        return false;
    }

    public void setUninstallBlocked(android.content.ComponentName a0, java.lang.String a1, boolean a2) {
    }

    public boolean isUninstallBlocked(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public boolean addCrossProfileWidgetProvider(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public boolean removeCrossProfileWidgetProvider(android.content.ComponentName a0, java.lang.String a1) {
        return false;
    }

    public java.util.List getCrossProfileWidgetProviders(android.content.ComponentName a0) {
        return null;
    }

    public void setUserIcon(android.content.ComponentName a0, android.graphics.Bitmap a1) {
    }

    public void setSystemUpdatePolicy(android.content.ComponentName a0, android.app.admin.SystemUpdatePolicy a1) {
    }

    public android.app.admin.SystemUpdatePolicy getSystemUpdatePolicy() {
        return null;
    }

    public boolean setKeyguardDisabled(android.content.ComponentName a0, boolean a1) {
        return false;
    }

    public boolean setStatusBarDisabled(android.content.ComponentName a0, boolean a1) {
        return false;
    }

    public boolean isStatusBarDisabled() {
        return false;
    }

    public android.app.admin.SystemUpdateInfo getPendingSystemUpdate(android.content.ComponentName a0) {
        return null;
    }

    public void setPermissionPolicy(android.content.ComponentName a0, int a1) {
    }

    public int getPermissionPolicy(android.content.ComponentName a0) {
        return 0;
    }

    public boolean setPermissionGrantState(android.content.ComponentName a0, java.lang.String a1, java.lang.String a2, int a3) {
        return false;
    }

    public int getPermissionGrantState(android.content.ComponentName a0, java.lang.String a1, java.lang.String a2) {
        return 0;
    }

    public boolean isProvisioningAllowed(java.lang.String a0) {
        return false;
    }

    public boolean isManagedProfile(android.content.ComponentName a0) {
        return false;
    }

    public java.lang.String getWifiMacAddress(android.content.ComponentName a0) {
        return null;
    }

    public void reboot(android.content.ComponentName a0) {
    }

    public void setShortSupportMessage(android.content.ComponentName a0, java.lang.CharSequence a1) {
    }

    public java.lang.CharSequence getShortSupportMessage(android.content.ComponentName a0) {
        return null;
    }

    public void setLongSupportMessage(android.content.ComponentName a0, java.lang.CharSequence a1) {
    }

    public java.lang.CharSequence getLongSupportMessage(android.content.ComponentName a0) {
        return null;
    }

    public android.app.admin.DevicePolicyManager getParentProfileInstance(android.content.ComponentName a0) {
        return null;
    }

    public void setSecurityLoggingEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean isSecurityLoggingEnabled(android.content.ComponentName a0) {
        return false;
    }

    public java.util.List retrieveSecurityLogs(android.content.ComponentName a0) {
        return null;
    }

    public java.util.List setMeteredDataDisabledPackages(android.content.ComponentName a0, java.util.List a1) {
        return null;
    }

    public java.util.List getMeteredDataDisabledPackages(android.content.ComponentName a0) {
        return null;
    }

    public java.util.List retrievePreRebootSecurityLogs(android.content.ComponentName a0) {
        return null;
    }

    public void setOrganizationColor(android.content.ComponentName a0, int a1) {
    }

    public int getOrganizationColor(android.content.ComponentName a0) {
        return 0;
    }

    public void setOrganizationName(android.content.ComponentName a0, java.lang.CharSequence a1) {
    }

    public java.lang.CharSequence getOrganizationName(android.content.ComponentName a0) {
        return null;
    }

    public void setAffiliationIds(android.content.ComponentName a0, java.util.Set a1) {
    }

    public java.util.Set getAffiliationIds(android.content.ComponentName a0) {
        return null;
    }

    public boolean isAffiliatedUser() {
        return false;
    }

    public void setBackupServiceEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean isBackupServiceEnabled(android.content.ComponentName a0) {
        return false;
    }

    public void setNetworkLoggingEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean isNetworkLoggingEnabled(android.content.ComponentName a0) {
        return false;
    }

    public java.util.List retrieveNetworkLogs(android.content.ComponentName a0, long a1) {
        return null;
    }

    public boolean bindDeviceAdminServiceAsUser(android.content.ComponentName a0, android.content.Intent a1, android.content.ServiceConnection a2, int a3, android.os.UserHandle a4) {
        return false;
    }

    public boolean bindDeviceAdminServiceAsUser(android.content.ComponentName a0, android.content.Intent a1, android.content.ServiceConnection a2, android.content.Context.BindServiceFlags a3, android.os.UserHandle a4) {
        return false;
    }

    public java.util.List getBindDeviceAdminTargetUsers(android.content.ComponentName a0) {
        return null;
    }

    public void clearApplicationUserData(android.content.ComponentName a0, java.lang.String a1, java.util.concurrent.Executor a2, android.app.admin.DevicePolicyManager.OnClearApplicationUserDataListener a3) {
    }

    public void setLogoutEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean isLogoutEnabled() {
        return false;
    }

    public void transferOwnership(android.content.ComponentName a0, android.content.ComponentName a1, android.os.PersistableBundle a2) {
    }

    public void setStartUserSessionMessage(android.content.ComponentName a0, java.lang.CharSequence a1) {
    }

    public void setEndUserSessionMessage(android.content.ComponentName a0, java.lang.CharSequence a1) {
    }

    public java.lang.CharSequence getStartUserSessionMessage(android.content.ComponentName a0) {
        return null;
    }

    public java.lang.CharSequence getEndUserSessionMessage(android.content.ComponentName a0) {
        return null;
    }

    public int addOverrideApn(android.content.ComponentName a0, android.telephony.data.ApnSetting a1) {
        return 0;
    }

    public boolean updateOverrideApn(android.content.ComponentName a0, int a1, android.telephony.data.ApnSetting a2) {
        return false;
    }

    public boolean removeOverrideApn(android.content.ComponentName a0, int a1) {
        return false;
    }

    public java.util.List getOverrideApns(android.content.ComponentName a0) {
        return null;
    }

    public void setOverrideApnsEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean isOverrideApnEnabled(android.content.ComponentName a0) {
        return false;
    }

    public android.os.PersistableBundle getTransferOwnershipBundle() {
        return null;
    }

    public int setGlobalPrivateDnsModeOpportunistic(android.content.ComponentName a0) {
        return 0;
    }

    public int setGlobalPrivateDnsModeSpecifiedHost(android.content.ComponentName a0, java.lang.String a1) {
        return 0;
    }

    public void installSystemUpdate(android.content.ComponentName a0, android.net.Uri a1, java.util.concurrent.Executor a2, android.app.admin.DevicePolicyManager.InstallSystemUpdateCallback a3) {
    }

    public int getGlobalPrivateDnsMode(android.content.ComponentName a0) {
        return 0;
    }

    public java.lang.String getGlobalPrivateDnsHost(android.content.ComponentName a0) {
        return null;
    }

    public void setCrossProfileCalendarPackages(android.content.ComponentName a0, java.util.Set a1) {
    }

    public java.util.Set getCrossProfileCalendarPackages(android.content.ComponentName a0) {
        return null;
    }

    public void setCrossProfilePackages(android.content.ComponentName a0, java.util.Set a1) {
    }

    public java.util.Set getCrossProfilePackages(android.content.ComponentName a0) {
        return null;
    }

    public void setUserControlDisabledPackages(android.content.ComponentName a0, java.util.List a1) {
    }

    public java.util.List getUserControlDisabledPackages(android.content.ComponentName a0) {
        return null;
    }

    public void setCommonCriteriaModeEnabled(android.content.ComponentName a0, boolean a1) {
    }

    public boolean isCommonCriteriaModeEnabled(android.content.ComponentName a0) {
        return false;
    }

    public int getPersonalAppsSuspendedReasons(android.content.ComponentName a0) {
        return 0;
    }

    public void setPersonalAppsSuspended(android.content.ComponentName a0, boolean a1) {
    }

    public void setManagedProfileMaximumTimeOff(android.content.ComponentName a0, long a1) {
    }

    public long getManagedProfileMaximumTimeOff(android.content.ComponentName a0) {
        return 0L;
    }

    public void acknowledgeDeviceCompliant() {
    }

    public boolean isComplianceAcknowledgementRequired() {
        return false;
    }

    public java.lang.String getEnrollmentSpecificId() {
        return null;
    }

    public void setOrganizationId(java.lang.String a0) {
    }

    public boolean canAdminGrantSensorsPermissions() {
        return false;
    }

    public void setUsbDataSignalingEnabled(boolean a0) {
    }

    public boolean isUsbDataSignalingEnabled() {
        return false;
    }

    public boolean canUsbDataSignalingBeDisabled() {
        return false;
    }

    public java.util.List listForegroundAffiliatedUsers() {
        return null;
    }

    public void setMinimumRequiredWifiSecurityLevel(int a0) {
    }

    public int getMinimumRequiredWifiSecurityLevel() {
        return 0;
    }

    public void setWifiSsidPolicy(android.app.admin.WifiSsidPolicy a0) {
    }

    public android.app.admin.WifiSsidPolicy getWifiSsidPolicy() {
        return null;
    }

    public android.app.admin.DevicePolicyResourcesManager getResources() {
        return null;
    }

    public java.lang.String getDevicePolicyManagementRoleHolderPackage() {
        return null;
    }

    public boolean isDeviceFinanced() {
        return false;
    }

    public java.util.Set getSubscriptionIds() {
        return null;
    }

    public class InstallSystemUpdateCallback {

        public static final int UPDATE_ERROR_BATTERY_LOW = 5;
        public static final int UPDATE_ERROR_FILE_NOT_FOUND = 4;
        public static final int UPDATE_ERROR_INCORRECT_OS_VERSION = 2;
        public static final int UPDATE_ERROR_UNKNOWN = 1;
        public static final int UPDATE_ERROR_UPDATE_FILE_INVALID = 3;

        public InstallSystemUpdateCallback() {
        }

        public void onInstallUpdateError(int a0, java.lang.String a1) {
        }
    }

    public interface OnClearApplicationUserDataListener {

        default void onApplicationUserDataCleared(java.lang.String a0, boolean a1) {
        }
    }
}
