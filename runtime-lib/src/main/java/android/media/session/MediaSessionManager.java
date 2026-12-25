package android.media.session;

/**
 * Guest 侧 android.media.session.MediaSessionManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaSessionManager {

    public MediaSessionManager() {
    }

    public void notifySession2Created(android.media.Session2Token a0) {
    }

    public java.util.List getActiveSessions(android.content.ComponentName a0) {
        return null;
    }

    public android.media.session.MediaSession.Token getMediaKeyEventSession() {
        return null;
    }

    public java.lang.String getMediaKeyEventSessionPackageName() {
        return null;
    }

    public java.util.List getSession2Tokens() {
        return null;
    }

    public void addOnActiveSessionsChangedListener(android.media.session.MediaSessionManager.OnActiveSessionsChangedListener a0, android.content.ComponentName a1) {
    }

    public void addOnActiveSessionsChangedListener(android.media.session.MediaSessionManager.OnActiveSessionsChangedListener a0, android.content.ComponentName a1, android.os.Handler a2) {
    }

    public void removeOnActiveSessionsChangedListener(android.media.session.MediaSessionManager.OnActiveSessionsChangedListener a0) {
    }

    public void addOnSession2TokensChangedListener(android.media.session.MediaSessionManager.OnSession2TokensChangedListener a0) {
    }

    public void addOnSession2TokensChangedListener(android.media.session.MediaSessionManager.OnSession2TokensChangedListener a0, android.os.Handler a1) {
    }

    public void removeOnSession2TokensChangedListener(android.media.session.MediaSessionManager.OnSession2TokensChangedListener a0) {
    }

    public boolean isTrustedForMediaControl(android.media.session.MediaSessionManager.RemoteUserInfo a0) {
        return false;
    }

    public void addOnMediaKeyEventSessionChangedListener(java.util.concurrent.Executor a0, android.media.session.MediaSessionManager.OnMediaKeyEventSessionChangedListener a1) {
    }

    public void removeOnMediaKeyEventSessionChangedListener(android.media.session.MediaSessionManager.OnMediaKeyEventSessionChangedListener a0) {
    }

    public interface OnActiveSessionsChangedListener {

        default void onActiveSessionsChanged(java.util.List a0) {
        }
    }

    public interface OnMediaKeyEventSessionChangedListener {

        default void onMediaKeyEventSessionChanged(java.lang.String a0, android.media.session.MediaSession.Token a1) {
        }
    }

    public interface OnSession2TokensChangedListener {

        default void onSession2TokensChanged(java.util.List a0) {
        }
    }

    public static final class RemoteUserInfo {
        private final String mPackageName;
        private final int mPid;
        private final int mUid;

        public RemoteUserInfo() {
            this("", 0, 0);
        }

        public RemoteUserInfo(String packageName, int pid, int uid) {
            mPackageName = packageName;
            mPid = pid;
            mUid = uid;
        }

        public String getPackageName() {
            return mPackageName;
        }

        public int getPid() {
            return mPid;
        }

        public int getUid() {
            return mUid;
        }

        @Override
        public boolean equals(Object o) {
            if (this == o) return true;
            if (!(o instanceof RemoteUserInfo)) return false;
            RemoteUserInfo other = (RemoteUserInfo) o;
            return mPid == other.mPid && mUid == other.mUid
                    && (mPackageName == null ? other.mPackageName == null
                    : mPackageName.equals(other.mPackageName));
        }

        @Override
        public int hashCode() {
            int result = mPackageName == null ? 0 : mPackageName.hashCode();
            result = 31 * result + mPid;
            result = 31 * result + mUid;
            return result;
        }
    }
}
