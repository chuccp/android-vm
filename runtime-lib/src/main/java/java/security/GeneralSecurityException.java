package java.security;

public class GeneralSecurityException extends Exception {
    private static final long serialVersionUID = 1L;

    public GeneralSecurityException() {
    }

    public GeneralSecurityException(String message) {
        super(message);
    }
}
