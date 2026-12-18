package android.hardware.fingerprint;

/**
 * Guest 侧 android.hardware.fingerprint.FingerprintManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class FingerprintManager {

    public static final int FINGERPRINT_ACQUIRED_GOOD = 0;
    public static final int FINGERPRINT_ACQUIRED_IMAGER_DIRTY = 3;
    public static final int FINGERPRINT_ACQUIRED_INSUFFICIENT = 2;
    public static final int FINGERPRINT_ACQUIRED_PARTIAL = 1;
    public static final int FINGERPRINT_ACQUIRED_TOO_FAST = 5;
    public static final int FINGERPRINT_ACQUIRED_TOO_SLOW = 4;
    public static final int FINGERPRINT_ERROR_CANCELED = 5;
    public static final int FINGERPRINT_ERROR_HW_NOT_PRESENT = 12;
    public static final int FINGERPRINT_ERROR_HW_UNAVAILABLE = 1;
    public static final int FINGERPRINT_ERROR_LOCKOUT = 7;
    public static final int FINGERPRINT_ERROR_LOCKOUT_PERMANENT = 9;
    public static final int FINGERPRINT_ERROR_NO_FINGERPRINTS = 11;
    public static final int FINGERPRINT_ERROR_NO_SPACE = 4;
    public static final int FINGERPRINT_ERROR_TIMEOUT = 3;
    public static final int FINGERPRINT_ERROR_UNABLE_TO_PROCESS = 2;
    public static final int FINGERPRINT_ERROR_USER_CANCELED = 10;
    public static final int FINGERPRINT_ERROR_VENDOR = 8;

    public FingerprintManager() {
    }

    public void authenticate(android.hardware.fingerprint.FingerprintManager.CryptoObject a0, android.os.CancellationSignal a1, int a2, android.hardware.fingerprint.FingerprintManager.AuthenticationCallback a3, android.os.Handler a4) {
    }

    public boolean hasEnrolledFingerprints() {
        return false;
    }

    public boolean isHardwareDetected() {
        return false;
    }

    public class AuthenticationCallback {

        public AuthenticationCallback() {
        }

        public void onAuthenticationError(int a0, java.lang.CharSequence a1) {
        }

        public void onAuthenticationHelp(int a0, java.lang.CharSequence a1) {
        }

        public void onAuthenticationSucceeded(android.hardware.fingerprint.FingerprintManager.AuthenticationResult a0) {
        }

        public void onAuthenticationFailed() {
        }
    }

    public class AuthenticationResult {

        public AuthenticationResult() {
        }

        public android.hardware.fingerprint.FingerprintManager.CryptoObject getCryptoObject() {
            return null;
        }
    }

    public final class CryptoObject {

        public CryptoObject() {
        }

        public CryptoObject(java.security.Signature a0) {
        }

        public CryptoObject(javax.crypto.Cipher a0) {
        }

        public CryptoObject(javax.crypto.Mac a0) {
        }

        public java.security.Signature getSignature() {
            return null;
        }

        public javax.crypto.Cipher getCipher() {
            return null;
        }

        public javax.crypto.Mac getMac() {
            return null;
        }
    }
}
