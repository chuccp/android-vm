package java.security.cert;

/** Minimal certificate type; trust-manager callbacks receive instances. */
public abstract class X509Certificate extends Certificate {
    protected X509Certificate() {
    }

    public abstract void checkValidity();
}
