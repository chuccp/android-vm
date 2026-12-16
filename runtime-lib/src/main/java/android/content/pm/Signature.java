package android.content.pm;

public class Signature {
    private byte[] mSignature;

    public Signature(byte[] signature) {
        mSignature = signature == null ? new byte[0] : signature.clone();
    }

    public byte[] toByteArray() {
        return mSignature == null ? new byte[0] : mSignature.clone();
    }
}
