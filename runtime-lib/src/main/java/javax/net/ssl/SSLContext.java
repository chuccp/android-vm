package javax.net.ssl;

import java.security.KeyManagementException;
import java.security.NoSuchAlgorithmException;
import java.security.Provider;
import java.security.SecureRandom;

/**
 * The VM's TLS stack is not available in this stripped build. Returning the
 * normal checked exception lets apps fall back instead of dereferencing a null
 * implementation during Application.onCreate.
 */
public class SSLContext {
    private SSLContext() {
    }

    public static SSLContext getInstance(String protocol) throws NoSuchAlgorithmException {
        throw new NoSuchAlgorithmException("TLS provider unavailable");
    }

    public static SSLContext getInstance(String protocol, Provider provider)
            throws NoSuchAlgorithmException {
        throw new NoSuchAlgorithmException("TLS provider unavailable");
    }

    public static SSLContext getInstance(String protocol, String provider)
            throws NoSuchAlgorithmException {
        throw new NoSuchAlgorithmException("TLS provider unavailable");
    }

    public void init(KeyManager[] km, TrustManager[] tm, SecureRandom random)
            throws KeyManagementException {
        throw new KeyManagementException("TLS provider unavailable");
    }

    public SSLSocketFactory getSocketFactory() {
        return null;
    }
}
