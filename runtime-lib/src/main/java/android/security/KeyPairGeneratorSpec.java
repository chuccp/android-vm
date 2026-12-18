package android.security;

/**
 * Guest 侧 android.security.KeyPairGeneratorSpec（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class KeyPairGeneratorSpec implements java.security.spec.AlgorithmParameterSpec {

    public KeyPairGeneratorSpec() {
    }

    public android.content.Context getContext() {
        return null;
    }

    public java.lang.String getKeystoreAlias() {
        return null;
    }

    public java.lang.String getKeyType() {
        return null;
    }

    public int getKeySize() {
        return 0;
    }

    public java.security.spec.AlgorithmParameterSpec getAlgorithmParameterSpec() {
        return null;
    }

    public javax.security.auth.x500.X500Principal getSubjectDN() {
        return null;
    }

    public java.math.BigInteger getSerialNumber() {
        return null;
    }

    public java.util.Date getStartDate() {
        return null;
    }

    public java.util.Date getEndDate() {
        return null;
    }

    public boolean isEncryptionRequired() {
        return false;
    }

    public final class Builder {

        public Builder() {
        }

        public Builder(android.content.Context a0) {
        }

        public android.security.KeyPairGeneratorSpec.Builder setAlias(java.lang.String a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setKeyType(java.lang.String a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setKeySize(int a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setAlgorithmParameterSpec(java.security.spec.AlgorithmParameterSpec a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setSubject(javax.security.auth.x500.X500Principal a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setSerialNumber(java.math.BigInteger a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setStartDate(java.util.Date a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setEndDate(java.util.Date a0) {
            return null;
        }

        public android.security.KeyPairGeneratorSpec.Builder setEncryptionRequired() {
            return null;
        }

        public android.security.KeyPairGeneratorSpec build() {
            return null;
        }
    }
}
