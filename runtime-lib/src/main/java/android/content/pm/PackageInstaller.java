package android.content.pm;

/**
 * Guest 侧 android.content.pm.PackageInstaller（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class PackageInstaller {

    public static final java.lang.String ACTION_SESSION_COMMITTED = "android.content.pm.action.SESSION_COMMITTED";
    public static final java.lang.String ACTION_SESSION_DETAILS = "android.content.pm.action.SESSION_DETAILS";
    public static final java.lang.String ACTION_SESSION_UPDATED = "android.content.pm.action.SESSION_UPDATED";
    public static final java.lang.String EXTRA_INSTALL_CONSTRAINTS = "android.content.pm.extra.INSTALL_CONSTRAINTS";
    public static final java.lang.String EXTRA_INSTALL_CONSTRAINTS_RESULT = "android.content.pm.extra.INSTALL_CONSTRAINTS_RESULT";
    public static final java.lang.String EXTRA_OTHER_PACKAGE_NAME = "android.content.pm.extra.OTHER_PACKAGE_NAME";
    public static final java.lang.String EXTRA_PACKAGE_NAME = "android.content.pm.extra.PACKAGE_NAME";
    public static final java.lang.String EXTRA_PRE_APPROVAL = "android.content.pm.extra.PRE_APPROVAL";
    public static final java.lang.String EXTRA_SESSION = "android.content.pm.extra.SESSION";
    public static final java.lang.String EXTRA_SESSION_ID = "android.content.pm.extra.SESSION_ID";
    public static final java.lang.String EXTRA_STATUS = "android.content.pm.extra.STATUS";
    public static final java.lang.String EXTRA_STATUS_MESSAGE = "android.content.pm.extra.STATUS_MESSAGE";
    public static final java.lang.String EXTRA_STORAGE_PATH = "android.content.pm.extra.STORAGE_PATH";
    public static final java.lang.String EXTRA_UNARCHIVE_ALL_USERS = "android.content.pm.extra.UNARCHIVE_ALL_USERS";
    public static final java.lang.String EXTRA_UNARCHIVE_ID = "android.content.pm.extra.UNARCHIVE_ID";
    public static final java.lang.String EXTRA_UNARCHIVE_PACKAGE_NAME = "android.content.pm.extra.UNARCHIVE_PACKAGE_NAME";
    public static final java.lang.String EXTRA_UNARCHIVE_STATUS = "android.content.pm.extra.UNARCHIVE_STATUS";
    public static final int PACKAGE_SOURCE_DOWNLOADED_FILE = 4;
    public static final int PACKAGE_SOURCE_LOCAL_FILE = 3;
    public static final int PACKAGE_SOURCE_OTHER = 1;
    public static final int PACKAGE_SOURCE_STORE = 2;
    public static final int PACKAGE_SOURCE_UNSPECIFIED = 0;
    public static final int STATUS_FAILURE = 1;
    public static final int STATUS_FAILURE_ABORTED = 3;
    public static final int STATUS_FAILURE_BLOCKED = 2;
    public static final int STATUS_FAILURE_CONFLICT = 5;
    public static final int STATUS_FAILURE_INCOMPATIBLE = 7;
    public static final int STATUS_FAILURE_INVALID = 4;
    public static final int STATUS_FAILURE_STORAGE = 6;
    public static final int STATUS_FAILURE_TIMEOUT = 8;
    public static final int STATUS_PENDING_USER_ACTION = -1;
    public static final int STATUS_SUCCESS = 0;
    public static final int UNARCHIVAL_ERROR_INSTALLER_DISABLED = 4;
    public static final int UNARCHIVAL_ERROR_INSTALLER_UNINSTALLED = 5;
    public static final int UNARCHIVAL_ERROR_INSUFFICIENT_STORAGE = 2;
    public static final int UNARCHIVAL_ERROR_NO_CONNECTIVITY = 3;
    public static final int UNARCHIVAL_ERROR_USER_ACTION_NEEDED = 1;
    public static final int UNARCHIVAL_GENERIC_ERROR = 100;
    public static final int UNARCHIVAL_OK = 0;

    public PackageInstaller() {
    }

    public int createSession(android.content.pm.PackageInstaller.SessionParams a0) {
        return 0;
    }

    public android.content.pm.PackageInstaller.Session openSession(int a0) {
        return null;
    }

    public void updateSessionAppIcon(int a0, android.graphics.Bitmap a1) {
    }

    public void updateSessionAppLabel(int a0, java.lang.CharSequence a1) {
    }

    public void abandonSession(int a0) {
    }

    public android.content.pm.PackageInstaller.SessionInfo getSessionInfo(int a0) {
        return null;
    }

    public java.util.List getAllSessions() {
        return null;
    }

    public java.util.List getMySessions() {
        return null;
    }

    public java.util.List getStagedSessions() {
        return null;
    }

    public android.content.pm.PackageInstaller.SessionInfo getActiveStagedSession() {
        return null;
    }

    public java.util.List getActiveStagedSessions() {
        return null;
    }

    public void uninstall(java.lang.String a0, android.content.IntentSender a1) {
    }

    public void uninstall(android.content.pm.VersionedPackage a0, android.content.IntentSender a1) {
    }

    public void uninstall(android.content.pm.VersionedPackage a0, int a1, android.content.IntentSender a2) {
    }

    public void installExistingPackage(java.lang.String a0, int a1, android.content.IntentSender a2) {
    }

    public void uninstallExistingPackage(java.lang.String a0, android.content.IntentSender a1) {
    }

    public void installPackageArchived(android.content.pm.ArchivedPackageInfo a0, android.content.pm.PackageInstaller.SessionParams a1, android.content.IntentSender a2) {
    }

    public void checkInstallConstraints(java.util.List a0, android.content.pm.PackageInstaller.InstallConstraints a1, java.util.concurrent.Executor a2, java.util.function.Consumer a3) {
    }

    public void waitForInstallConstraints(java.util.List a0, android.content.pm.PackageInstaller.InstallConstraints a1, android.content.IntentSender a2, long a3) {
    }

    public void commitSessionAfterInstallConstraintsAreMet(int a0, android.content.IntentSender a1, android.content.pm.PackageInstaller.InstallConstraints a2, long a3) {
    }

    public void registerSessionCallback(android.content.pm.PackageInstaller.SessionCallback a0) {
    }

    public void registerSessionCallback(android.content.pm.PackageInstaller.SessionCallback a0, android.os.Handler a1) {
    }

    public void unregisterSessionCallback(android.content.pm.PackageInstaller.SessionCallback a0) {
    }

    public void requestArchive(java.lang.String a0, android.content.IntentSender a1) {
    }

    public void requestUnarchive(java.lang.String a0, android.content.IntentSender a1) {
    }

    public void reportUnarchivalStatus(int a0, int a1, long a2, android.app.PendingIntent a3) {
    }

    public void reportUnarchivalState(android.content.pm.PackageInstaller.UnarchivalState a0) {
    }

    public final class InstallConstraints implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public static final android.content.pm.PackageInstaller.InstallConstraints GENTLE_UPDATE = null;

        public InstallConstraints() {
        }

        public boolean isDeviceIdleRequired() {
            return false;
        }

        public boolean isAppNotForegroundRequired() {
            return false;
        }

        public boolean isAppNotInteractingRequired() {
            return false;
        }

        public boolean isAppNotTopVisibleRequired() {
            return false;
        }

        public boolean isNotInCallRequired() {
            return false;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public int describeContents() {
            return 0;
        }

        public final class Builder {

            public Builder() {
            }

            public android.content.pm.PackageInstaller.InstallConstraints.Builder setDeviceIdleRequired() {
                return null;
            }

            public android.content.pm.PackageInstaller.InstallConstraints.Builder setAppNotForegroundRequired() {
                return null;
            }

            public android.content.pm.PackageInstaller.InstallConstraints.Builder setAppNotInteractingRequired() {
                return null;
            }

            public android.content.pm.PackageInstaller.InstallConstraints.Builder setAppNotTopVisibleRequired() {
                return null;
            }

            public android.content.pm.PackageInstaller.InstallConstraints.Builder setNotInCallRequired() {
                return null;
            }

            public android.content.pm.PackageInstaller.InstallConstraints build() {
                return null;
            }
        }
    }

    public final class InstallConstraintsResult implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public InstallConstraintsResult() {
        }

        public boolean areAllConstraintsSatisfied() {
            return false;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public int describeContents() {
            return 0;
        }
    }

    public final class PreapprovalDetails implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public PreapprovalDetails() {
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public int describeContents() {
            return 0;
        }

        public android.graphics.Bitmap getIcon() {
            return null;
        }

        public java.lang.CharSequence getLabel() {
            return null;
        }


        public java.lang.String getPackageName() {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }

        public final class Builder {

            public Builder() {
            }

            public android.content.pm.PackageInstaller.PreapprovalDetails.Builder setIcon(android.graphics.Bitmap a0) {
                return null;
            }

            public android.content.pm.PackageInstaller.PreapprovalDetails.Builder setLabel(java.lang.CharSequence a0) {
                return null;
            }


            public android.content.pm.PackageInstaller.PreapprovalDetails.Builder setPackageName(java.lang.String a0) {
                return null;
            }

            public android.content.pm.PackageInstaller.PreapprovalDetails build() {
                return null;
            }
        }
    }

    public class Session implements java.io.Closeable {

        public Session() {
        }

        public void setStagingProgress(float a0) {
        }

        public java.io.OutputStream openWrite(java.lang.String a0, long a1, long a2) {
            return null;
        }

        public void fsync(java.io.OutputStream a0) {
        }

        public java.lang.String[] getNames() {
            return null;
        }

        public java.io.InputStream openRead(java.lang.String a0) {
            return null;
        }

        public void removeSplit(java.lang.String a0) {
        }

        public void setChecksums(java.lang.String a0, java.util.List a1, byte[] a2) {
        }

        public void requestChecksums(java.lang.String a0, int a1, java.util.List a2, java.util.concurrent.Executor a3, android.content.pm.PackageManager.OnChecksumsReadyListener a4) {
        }

        public void commit(android.content.IntentSender a0) {
        }

        public void transfer(java.lang.String a0) {
        }

        public void close() {
        }

        public void abandon() {
        }

        public boolean isMultiPackage() {
            return false;
        }

        public boolean isStaged() {
            return false;
        }

        public int getParentSessionId() {
            return 0;
        }

        public int[] getChildSessionIds() {
            return null;
        }

        public void addChildSessionId(int a0) {
        }

        public void removeChildSessionId(int a0) {
        }

        public android.os.PersistableBundle getAppMetadata() {
            return null;
        }

        public void setAppMetadata(android.os.PersistableBundle a0) {
        }

        public void requestUserPreapproval(android.content.pm.PackageInstaller.PreapprovalDetails a0, android.content.IntentSender a1) {
        }

        public boolean isApplicationEnabledSettingPersistent() {
            return false;
        }

        public boolean isRequestUpdateOwnership() {
            return false;
        }
    }

    public class SessionCallback {

        public SessionCallback() {
        }

        public void onCreated(int a0) {
        }

        public void onBadgingChanged(int a0) {
        }

        public void onActiveChanged(int a0, boolean a1) {
        }

        public void onProgressChanged(int a0, float a1) {
        }

        public void onFinished(int a0, boolean a1) {
        }
    }

    public class SessionInfo implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public static final int INVALID_ID = -1;
        public static final int SESSION_ACTIVATION_FAILED = 2;
        public static final int SESSION_CONFLICT = 4;
        public static final int SESSION_NO_ERROR = 0;
        public static final int SESSION_UNKNOWN_ERROR = 3;
        public static final int SESSION_VERIFICATION_FAILED = 1;
        public static final int STAGED_SESSION_ACTIVATION_FAILED = 2;
        public static final int STAGED_SESSION_CONFLICT = 4;
        public static final int STAGED_SESSION_NO_ERROR = 0;
        public static final int STAGED_SESSION_UNKNOWN = 3;
        public static final int STAGED_SESSION_VERIFICATION_FAILED = 1;

        public SessionInfo() {
        }

        public int getSessionId() {
            return 0;
        }

        public android.os.UserHandle getUser() {
            return null;
        }

        public java.lang.String getInstallerPackageName() {
            return null;
        }

        public java.lang.String getInstallerAttributionTag() {
            return null;
        }

        public float getProgress() {
            return 0.0f;
        }

        public boolean isActive() {
            return false;
        }

        public boolean isSealed() {
            return false;
        }

        public int getInstallReason() {
            return 0;
        }

        public java.lang.String getAppPackageName() {
            return null;
        }

        public android.graphics.Bitmap getAppIcon() {
            return null;
        }

        public java.lang.CharSequence getAppLabel() {
            return null;
        }

        public android.content.Intent createDetailsIntent() {
            return null;
        }

        public int getMode() {
            return 0;
        }

        public int getInstallLocation() {
            return 0;
        }

        public long getSize() {
            return 0L;
        }

        public android.net.Uri getOriginatingUri() {
            return null;
        }

        public int getOriginatingUid() {
            return 0;
        }

        public android.net.Uri getReferrerUri() {
            return null;
        }

        public boolean getDontKillApp() {
            return false;
        }

        public int getPackageSource() {
            return 0;
        }

        public boolean isMultiPackage() {
            return false;
        }

        public boolean isStaged() {
            return false;
        }

        public boolean isStagedSessionActive() {
            return false;
        }

        public int getParentSessionId() {
            return 0;
        }

        public boolean hasParentSessionId() {
            return false;
        }

        public int[] getChildSessionIds() {
            return null;
        }

        public boolean isStagedSessionApplied() {
            return false;
        }

        public boolean isStagedSessionReady() {
            return false;
        }

        public boolean isStagedSessionFailed() {
            return false;
        }

        public int getStagedSessionErrorCode() {
            return 0;
        }

        public java.lang.String getStagedSessionErrorMessage() {
            return null;
        }

        public boolean isCommitted() {
            return false;
        }

        public long getCreatedMillis() {
            return 0L;
        }

        public long getUpdatedMillis() {
            return 0L;
        }

        public int getRequireUserAction() {
            return 0;
        }

        public int getInstallerUid() {
            return 0;
        }

        public boolean isApplicationEnabledSettingPersistent() {
            return false;
        }

        public boolean isPreApprovalRequested() {
            return false;
        }

        public boolean isRequestUpdateOwnership() {
            return false;
        }

        public boolean isUnarchival() {
            return false;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }

    public class SessionParams implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public static final int MODE_FULL_INSTALL = 1;
        public static final int MODE_INHERIT_EXISTING = 2;
        public static final int PERMISSION_STATE_DEFAULT = 0;
        public static final int PERMISSION_STATE_DENIED = 2;
        public static final int PERMISSION_STATE_GRANTED = 1;
        public static final java.util.Set RESTRICTED_PERMISSIONS_ALL = null;
        public static final int USER_ACTION_NOT_REQUIRED = 2;
        public static final int USER_ACTION_REQUIRED = 1;
        public static final int USER_ACTION_UNSPECIFIED = 0;

        public SessionParams() {
        }

        public SessionParams(int a0) {
        }

        public void setInstallLocation(int a0) {
        }

        public void setSize(long a0) {
        }

        public void setAppPackageName(java.lang.String a0) {
        }

        public void setAppIcon(android.graphics.Bitmap a0) {
        }

        public void setAppLabel(java.lang.CharSequence a0) {
        }

        public void setOriginatingUri(android.net.Uri a0) {
        }

        public void setOriginatingUid(int a0) {
        }

        public void setReferrerUri(android.net.Uri a0) {
        }

        public android.content.pm.PackageInstaller.SessionParams setPermissionState(java.lang.String a0, int a1) {
            return null;
        }

        public void setPackageSource(int a0) {
        }

        public void setWhitelistedRestrictedPermissions(java.util.Set a0) {
        }

        public void setAutoRevokePermissionsMode(boolean a0) {
        }

        public void setDontKillApp(boolean a0) {
        }

        public void setInstallReason(int a0) {
        }

        public void setInstallerPackageName(java.lang.String a0) {
        }

        public void setMultiPackage() {
        }

        public void setRequireUserAction(int a0) {
        }

        public void setInstallScenario(int a0) {
        }

        public void setApplicationEnabledSettingPersistent() {
        }

        public void setRequestUpdateOwnership(boolean a0) {
        }

        public void setUnarchiveId(int a0) {
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }

    public final class UnarchivalState {

        public UnarchivalState() {
        }

        public static android.content.pm.PackageInstaller.UnarchivalState createOkState(int a0) {
            return null;
        }

        public static android.content.pm.PackageInstaller.UnarchivalState createUserActionRequiredState(int a0, android.app.PendingIntent a1) {
            return null;
        }

        public static android.content.pm.PackageInstaller.UnarchivalState createInsufficientStorageState(int a0, long a1, android.app.PendingIntent a2) {
            return null;
        }

        public static android.content.pm.PackageInstaller.UnarchivalState createNoConnectivityState(int a0) {
            return null;
        }

        public static android.content.pm.PackageInstaller.UnarchivalState createGenericErrorState(int a0) {
            return null;
        }
    }
}
