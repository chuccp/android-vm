package sun.security.jca;

import java.security.SecureRandom;
import java.security.cert.Certificate;

/** Utility methods shared by JCA service providers. */
public final class JCAUtil {
    private static final int ARRAY_SIZE = 4096;
    private static volatile SecureRandom def;

    private JCAUtil() {
    }

    public static SecureRandom getDefSecureRandom() {
        SecureRandom result = def;
        if (result == null) {
            result = new SecureRandom();
            def = result;
        }
        return result;
    }

    public static int getTempArraySize(int len) {
        return Math.min(ARRAY_SIZE, len);
    }

    public static void tryCommitCertEvent(Certificate cert) {
    }
}
