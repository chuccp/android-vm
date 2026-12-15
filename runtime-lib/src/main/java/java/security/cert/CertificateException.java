package java.security.cert;

public class CertificateException extends java.security.GeneralSecurityException {
    private static final long serialVersionUID = 1L;

    public CertificateException() {
    }

    public CertificateException(String message) {
        super(message);
    }
}
