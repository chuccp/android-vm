package android.media;

/**
 * Guest 侧 android.media.MediaDrm（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class MediaDrm implements java.lang.AutoCloseable {

    public static final int EVENT_KEY_EXPIRED = 3;
    public static final int EVENT_KEY_REQUIRED = 2;
    public static final int EVENT_PROVISION_REQUIRED = 1;
    public static final int EVENT_SESSION_RECLAIMED = 5;
    public static final int EVENT_VENDOR_DEFINED = 4;
    public static final int HDCP_LEVEL_UNKNOWN = 0;
    public static final int HDCP_NONE = 1;
    public static final int HDCP_NO_DIGITAL_OUTPUT = 2147483647;
    public static final int HDCP_V1 = 2;
    public static final int HDCP_V2 = 3;
    public static final int HDCP_V2_1 = 4;
    public static final int HDCP_V2_2 = 5;
    public static final int HDCP_V2_3 = 6;
    public static final int KEY_TYPE_OFFLINE = 2;
    public static final int KEY_TYPE_RELEASE = 3;
    public static final int KEY_TYPE_STREAMING = 1;
    public static final int OFFLINE_LICENSE_STATE_RELEASED = 2;
    public static final int OFFLINE_LICENSE_STATE_UNKNOWN = 0;
    public static final int OFFLINE_LICENSE_STATE_USABLE = 1;
    public static final java.lang.String PROPERTY_ALGORITHMS = "algorithms";
    public static final java.lang.String PROPERTY_DESCRIPTION = "description";
    public static final java.lang.String PROPERTY_DEVICE_UNIQUE_ID = "deviceUniqueId";
    public static final java.lang.String PROPERTY_VENDOR = "vendor";
    public static final java.lang.String PROPERTY_VERSION = "version";
    public static final int SECURITY_LEVEL_HW_SECURE_ALL = 5;
    public static final int SECURITY_LEVEL_HW_SECURE_CRYPTO = 3;
    public static final int SECURITY_LEVEL_HW_SECURE_DECODE = 4;
    public static final int SECURITY_LEVEL_SW_SECURE_CRYPTO = 1;
    public static final int SECURITY_LEVEL_SW_SECURE_DECODE = 2;
    public static final int SECURITY_LEVEL_UNKNOWN = 0;

    public MediaDrm() {
    }

    public MediaDrm(java.util.UUID a0) {
    }

    public static boolean isCryptoSchemeSupported(java.util.UUID a0) {
        return false;
    }

    public static boolean isCryptoSchemeSupported(java.util.UUID a0, java.lang.String a1) {
        return false;
    }

    public static boolean isCryptoSchemeSupported(java.util.UUID a0, java.lang.String a1, int a2) {
        return false;
    }

    public static java.util.List getSupportedCryptoSchemes() {
        return null;
    }

    public void setOnExpirationUpdateListener(android.media.MediaDrm.OnExpirationUpdateListener a0, android.os.Handler a1) {
    }

    public void setOnExpirationUpdateListener(java.util.concurrent.Executor a0, android.media.MediaDrm.OnExpirationUpdateListener a1) {
    }

    public void clearOnExpirationUpdateListener() {
    }

    public void setOnKeyStatusChangeListener(android.media.MediaDrm.OnKeyStatusChangeListener a0, android.os.Handler a1) {
    }

    public void setOnKeyStatusChangeListener(java.util.concurrent.Executor a0, android.media.MediaDrm.OnKeyStatusChangeListener a1) {
    }

    public void clearOnKeyStatusChangeListener() {
    }

    public void setOnSessionLostStateListener(android.media.MediaDrm.OnSessionLostStateListener a0, android.os.Handler a1) {
    }

    public void setOnSessionLostStateListener(java.util.concurrent.Executor a0, android.media.MediaDrm.OnSessionLostStateListener a1) {
    }

    public void clearOnSessionLostStateListener() {
    }

    public void setOnEventListener(android.media.MediaDrm.OnEventListener a0) {
    }

    public void setOnEventListener(android.media.MediaDrm.OnEventListener a0, android.os.Handler a1) {
    }

    public void setOnEventListener(java.util.concurrent.Executor a0, android.media.MediaDrm.OnEventListener a1) {
    }

    public void clearOnEventListener() {
    }

    public byte[] openSession() {
        return null;
    }

    public byte[] openSession(int a0) {
        return null;
    }

    public void closeSession(byte[] a0) {
    }

    public android.media.MediaDrm.KeyRequest getKeyRequest(byte[] a0, byte[] a1, java.lang.String a2, int a3, java.util.HashMap a4) {
        return null;
    }

    public byte[] provideKeyResponse(byte[] a0, byte[] a1) {
        return null;
    }

    public void restoreKeys(byte[] a0, byte[] a1) {
    }

    public void removeKeys(byte[] a0) {
    }

    public java.util.HashMap queryKeyStatus(byte[] a0) {
        return null;
    }

    public android.media.MediaDrm.ProvisionRequest getProvisionRequest() {
        return null;
    }

    public void provideProvisionResponse(byte[] a0) {
    }

    public java.util.List getOfflineLicenseKeySetIds() {
        return null;
    }

    public void removeOfflineLicense(byte[] a0) {
    }

    public int getOfflineLicenseState(byte[] a0) {
        return 0;
    }

    public java.util.List getSecureStops() {
        return null;
    }

    public java.util.List getSecureStopIds() {
        return null;
    }

    public byte[] getSecureStop(byte[] a0) {
        return null;
    }

    public void releaseSecureStops(byte[] a0) {
    }

    public void removeSecureStop(byte[] a0) {
    }

    public void removeAllSecureStops() {
    }

    public void releaseAllSecureStops() {
    }

    public int getConnectedHdcpLevel() {
        return 0;
    }

    public int getMaxHdcpLevel() {
        return 0;
    }

    public int getOpenSessionCount() {
        return 0;
    }

    public int getMaxSessionCount() {
        return 0;
    }

    public static int getMaxSecurityLevel() {
        return 0;
    }

    public int getSecurityLevel(byte[] a0) {
        return 0;
    }

    public java.lang.String getPropertyString(java.lang.String a0) {
        return null;
    }

    public void setPropertyString(java.lang.String a0, java.lang.String a1) {
    }

    public byte[] getPropertyByteArray(java.lang.String a0) {
        return null;
    }

    public void setPropertyByteArray(java.lang.String a0, byte[] a1) {
    }

    public android.os.PersistableBundle getMetrics() {
        return null;
    }

    public android.media.MediaDrm.CryptoSession getCryptoSession(byte[] a0, java.lang.String a1, java.lang.String a2) {
        return null;
    }

    public boolean requiresSecureDecoder(java.lang.String a0) {
        return false;
    }

    public boolean requiresSecureDecoder(java.lang.String a0, int a1) {
        return false;
    }

    public void finalize() {
    }

    public void close() {
    }

    public void release() {
    }

    public android.media.MediaDrm.PlaybackComponent getPlaybackComponent(byte[] a0) {
        return null;
    }

    public java.util.List getLogMessages() {
        return null;
    }

    public final class CryptoSession {

        public CryptoSession() {
        }

        public CryptoSession(android.media.MediaDrm a0) {
        }

        public byte[] encrypt(byte[] a0, byte[] a1, byte[] a2) {
            return null;
        }

        public byte[] decrypt(byte[] a0, byte[] a1, byte[] a2) {
            return null;
        }

        public byte[] sign(byte[] a0, byte[] a1) {
            return null;
        }

        public boolean verify(byte[] a0, byte[] a1, byte[] a2) {
            return false;
        }
    }

    public final class ErrorCodes {

        public static final int ERROR_CERTIFICATE_MALFORMED = 10;
        public static final int ERROR_CERTIFICATE_MISSING = 11;
        public static final int ERROR_CRYPTO_LIBRARY = 12;
        public static final int ERROR_FRAME_TOO_LARGE = 8;
        public static final int ERROR_GENERIC_OEM = 13;
        public static final int ERROR_GENERIC_PLUGIN = 14;
        public static final int ERROR_INIT_DATA = 15;
        public static final int ERROR_INSUFFICIENT_OUTPUT_PROTECTION = 4;
        public static final int ERROR_INSUFFICIENT_SECURITY = 7;
        public static final int ERROR_KEY_EXPIRED = 2;
        public static final int ERROR_KEY_NOT_LOADED = 16;
        public static final int ERROR_LICENSE_PARSE = 17;
        public static final int ERROR_LICENSE_POLICY = 18;
        public static final int ERROR_LICENSE_RELEASE = 19;
        public static final int ERROR_LICENSE_REQUEST_REJECTED = 20;
        public static final int ERROR_LICENSE_RESTORE = 21;
        public static final int ERROR_LICENSE_STATE = 22;
        public static final int ERROR_LOST_STATE = 9;
        public static final int ERROR_MEDIA_FRAMEWORK = 23;
        public static final int ERROR_NO_KEY = 1;
        public static final int ERROR_PROVISIONING_CERTIFICATE = 24;
        public static final int ERROR_PROVISIONING_CONFIG = 25;
        public static final int ERROR_PROVISIONING_PARSE = 26;
        public static final int ERROR_PROVISIONING_REQUEST_REJECTED = 27;
        public static final int ERROR_PROVISIONING_RETRY = 28;
        public static final int ERROR_RESOURCE_BUSY = 3;
        public static final int ERROR_RESOURCE_CONTENTION = 29;
        public static final int ERROR_SECURE_STOP_RELEASE = 30;
        public static final int ERROR_SESSION_NOT_OPENED = 5;
        public static final int ERROR_STORAGE_READ = 31;
        public static final int ERROR_STORAGE_WRITE = 32;
        public static final int ERROR_UNKNOWN = 0;
        public static final int ERROR_UNSUPPORTED_OPERATION = 6;
        public static final int ERROR_ZERO_SUBSAMPLES = 33;

        public ErrorCodes() {
        }
    }

    public final class KeyRequest {

        public static final int REQUEST_TYPE_INITIAL = 0;
        public static final int REQUEST_TYPE_NONE = 3;
        public static final int REQUEST_TYPE_RELEASE = 2;
        public static final int REQUEST_TYPE_RENEWAL = 1;
        public static final int REQUEST_TYPE_UPDATE = 4;

        public KeyRequest() {
        }

        public byte[] getData() {
            return null;
        }

        public java.lang.String getDefaultUrl() {
            return null;
        }

        public int getRequestType() {
            return 0;
        }
    }

    public final class KeyStatus {

        public static final int STATUS_EXPIRED = 1;
        public static final int STATUS_INTERNAL_ERROR = 4;
        public static final int STATUS_OUTPUT_NOT_ALLOWED = 2;
        public static final int STATUS_PENDING = 3;
        public static final int STATUS_USABLE = 0;
        public static final int STATUS_USABLE_IN_FUTURE = 5;

        public KeyStatus() {
        }

        public int getStatusCode() {
            return 0;
        }

        public byte[] getKeyId() {
            return null;
        }
    }

    public final class LogMessage {

        public LogMessage() {
        }

        public long getTimestampMillis() {
            return 0L;
        }

        public int getPriority() {
            return 0;
        }

        public java.lang.String getMessage() {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }
    }

    public final class MediaDrmStateException extends java.lang.IllegalStateException implements android.media.MediaDrmThrowable {

        public MediaDrmStateException() {
        }

        public int getErrorCode() {
            return 0;
        }

        public int getVendorError() {
            return 0;
        }

        public int getOemError() {
            return 0;
        }

        public int getErrorContext() {
            return 0;
        }

        public boolean isTransient() {
            return false;
        }

        public java.lang.String getDiagnosticInfo() {
            return null;
        }
    }

    public final class MetricsConstants {

        public static final java.lang.String CLOSE_SESSION_ERROR_COUNT = "drm.mediadrm.close_session.error.count";
        public static final java.lang.String CLOSE_SESSION_ERROR_LIST = "drm.mediadrm.close_session.error.list";
        public static final java.lang.String CLOSE_SESSION_OK_COUNT = "drm.mediadrm.close_session.ok.count";
        public static final java.lang.String EVENT_KEY_EXPIRED_COUNT = "drm.mediadrm.event.KEY_EXPIRED.count";
        public static final java.lang.String EVENT_KEY_NEEDED_COUNT = "drm.mediadrm.event.KEY_NEEDED.count";
        public static final java.lang.String EVENT_PROVISION_REQUIRED_COUNT = "drm.mediadrm.event.PROVISION_REQUIRED.count";
        public static final java.lang.String EVENT_SESSION_RECLAIMED_COUNT = "drm.mediadrm.event.SESSION_RECLAIMED.count";
        public static final java.lang.String EVENT_VENDOR_DEFINED_COUNT = "drm.mediadrm.event.VENDOR_DEFINED.count";
        public static final java.lang.String GET_DEVICE_UNIQUE_ID_ERROR_COUNT = "drm.mediadrm.get_device_unique_id.error.count";
        public static final java.lang.String GET_DEVICE_UNIQUE_ID_ERROR_LIST = "drm.mediadrm.get_device_unique_id.error.list";
        public static final java.lang.String GET_DEVICE_UNIQUE_ID_OK_COUNT = "drm.mediadrm.get_device_unique_id.ok.count";
        public static final java.lang.String GET_KEY_REQUEST_ERROR_COUNT = "drm.mediadrm.get_key_request.error.count";
        public static final java.lang.String GET_KEY_REQUEST_ERROR_LIST = "drm.mediadrm.get_key_request.error.list";
        public static final java.lang.String GET_KEY_REQUEST_OK_COUNT = "drm.mediadrm.get_key_request.ok.count";
        public static final java.lang.String GET_KEY_REQUEST_OK_TIME_MICROS = "drm.mediadrm.get_key_request.ok.average_time_micros";
        public static final java.lang.String GET_PROVISION_REQUEST_ERROR_COUNT = "drm.mediadrm.get_provision_request.error.count";
        public static final java.lang.String GET_PROVISION_REQUEST_ERROR_LIST = "drm.mediadrm.get_provision_request.error.list";
        public static final java.lang.String GET_PROVISION_REQUEST_OK_COUNT = "drm.mediadrm.get_provision_request.ok.count";
        public static final java.lang.String KEY_STATUS_EXPIRED_COUNT = "drm.mediadrm.key_status.EXPIRED.count";
        public static final java.lang.String KEY_STATUS_INTERNAL_ERROR_COUNT = "drm.mediadrm.key_status.INTERNAL_ERROR.count";
        public static final java.lang.String KEY_STATUS_OUTPUT_NOT_ALLOWED_COUNT = "drm.mediadrm.key_status_change.OUTPUT_NOT_ALLOWED.count";
        public static final java.lang.String KEY_STATUS_PENDING_COUNT = "drm.mediadrm.key_status_change.PENDING.count";
        public static final java.lang.String KEY_STATUS_USABLE_COUNT = "drm.mediadrm.key_status_change.USABLE.count";
        public static final java.lang.String OPEN_SESSION_ERROR_COUNT = "drm.mediadrm.open_session.error.count";
        public static final java.lang.String OPEN_SESSION_ERROR_LIST = "drm.mediadrm.open_session.error.list";
        public static final java.lang.String OPEN_SESSION_OK_COUNT = "drm.mediadrm.open_session.ok.count";
        public static final java.lang.String PROVIDE_KEY_RESPONSE_ERROR_COUNT = "drm.mediadrm.provide_key_response.error.count";
        public static final java.lang.String PROVIDE_KEY_RESPONSE_ERROR_LIST = "drm.mediadrm.provide_key_response.error.list";
        public static final java.lang.String PROVIDE_KEY_RESPONSE_OK_COUNT = "drm.mediadrm.provide_key_response.ok.count";
        public static final java.lang.String PROVIDE_KEY_RESPONSE_OK_TIME_MICROS = "drm.mediadrm.provide_key_response.ok.average_time_micros";
        public static final java.lang.String PROVIDE_PROVISION_RESPONSE_ERROR_COUNT = "drm.mediadrm.provide_provision_response.error.count";
        public static final java.lang.String PROVIDE_PROVISION_RESPONSE_ERROR_LIST = "drm.mediadrm.provide_provision_response.error.list";
        public static final java.lang.String PROVIDE_PROVISION_RESPONSE_OK_COUNT = "drm.mediadrm.provide_provision_response.ok.count";
        public static final java.lang.String SESSION_END_TIMES_MS = "drm.mediadrm.session_end_times_ms";
        public static final java.lang.String SESSION_START_TIMES_MS = "drm.mediadrm.session_start_times_ms";

        public MetricsConstants() {
        }
    }

    public interface OnEventListener {

        default void onEvent(android.media.MediaDrm a0, byte[] a1, int a2, int a3, byte[] a4) {
        }
    }

    public interface OnExpirationUpdateListener {

        default void onExpirationUpdate(android.media.MediaDrm a0, byte[] a1, long a2) {
        }
    }

    public interface OnKeyStatusChangeListener {

        default void onKeyStatusChange(android.media.MediaDrm a0, byte[] a1, java.util.List a2, boolean a3) {
        }
    }

    public interface OnSessionLostStateListener {

        default void onSessionLostState(android.media.MediaDrm a0, byte[] a1) {
        }
    }

    public final class PlaybackComponent {

        public PlaybackComponent() {
        }

        public PlaybackComponent(android.media.MediaDrm a0) {
        }

        public void setLogSessionId(android.media.metrics.LogSessionId a0) {
        }

        public android.media.metrics.LogSessionId getLogSessionId() {
            return null;
        }
    }

    public final class ProvisionRequest {

        public ProvisionRequest() {
        }

        public byte[] getData() {
            return null;
        }

        public java.lang.String getDefaultUrl() {
            return null;
        }
    }

    public final class SessionException extends java.lang.RuntimeException implements android.media.MediaDrmThrowable {

        public static final int ERROR_RESOURCE_CONTENTION = 1;
        public static final int ERROR_UNKNOWN = 0;

        public SessionException() {
        }

        public SessionException(int a0, java.lang.String a1) {
        }

        public int getErrorCode() {
            return 0;
        }

        public int getVendorError() {
            return 0;
        }

        public int getOemError() {
            return 0;
        }

        public int getErrorContext() {
            return 0;
        }

        public boolean isTransient() {
            return false;
        }
    }
}
