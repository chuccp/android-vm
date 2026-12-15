package javax.net.ssl;

public abstract class HttpsURLConnection {
    private static SSLSocketFactory defaultSocketFactory;
    private static HostnameVerifier defaultHostnameVerifier;

    protected HttpsURLConnection() {
    }

    public static void setDefaultSSLSocketFactory(SSLSocketFactory factory) {
        defaultSocketFactory = factory;
    }

    public static SSLSocketFactory getDefaultSSLSocketFactory() {
        return defaultSocketFactory;
    }

    public static void setDefaultHostnameVerifier(HostnameVerifier verifier) {
        defaultHostnameVerifier = verifier;
    }

    public static HostnameVerifier getDefaultHostnameVerifier() {
        return defaultHostnameVerifier;
    }
}
