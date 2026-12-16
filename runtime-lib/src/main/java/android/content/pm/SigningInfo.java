package android.content.pm;

public class SigningInfo {
    private final Signature[] mSignatures;

    public SigningInfo() {
        mSignatures = new Signature[0];
    }

    public SigningInfo(Signature[] signatures) {
        mSignatures = signatures == null ? new Signature[0] : signatures;
    }

    public boolean hasMultipleSigners() {
        return mSignatures != null && mSignatures.length > 1;
    }

    public Signature[] getApkContentsSigners() {
        return mSignatures == null ? new Signature[0] : mSignatures;
    }

    public Signature[] getSigningCertificateHistory() {
        return getApkContentsSigners();
    }
}
