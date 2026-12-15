package java.security;

public class KeyManagementException extends GeneralSecurityException {
    private static final long serialVersionUID = 1L;

    public KeyManagementException() {
    }

    public KeyManagementException(String message) {
        super(message);
    }
}
