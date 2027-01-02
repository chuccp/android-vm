package android.security.keystore;

/**
 * Guest 侧 android.security.keystore.KeyGenParameterSpec（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class KeyGenParameterSpec implements java.security.spec.AlgorithmParameterSpec {

    public KeyGenParameterSpec() {
    }

    public java.lang.String getKeystoreAlias() {
        return null;
    }

    public int getKeySize() {
        return 0;
    }

    public java.security.spec.AlgorithmParameterSpec getAlgorithmParameterSpec() {
        return null;
    }

    public javax.security.auth.x500.X500Principal getCertificateSubject() {
        return null;
    }

    public java.math.BigInteger getCertificateSerialNumber() {
        return null;
    }

    public java.util.Date getCertificateNotBefore() {
        return null;
    }

    public java.util.Date getCertificateNotAfter() {
        return null;
    }

    public java.util.Date getKeyValidityStart() {
        return null;
    }

    public java.util.Date getKeyValidityForConsumptionEnd() {
        return null;
    }

    public java.util.Date getKeyValidityForOriginationEnd() {
        return null;
    }

    public int getPurposes() {
        return 0;
    }

    public java.lang.String[] getDigests() {
        return null;
    }

    public boolean isDigestsSpecified() {
        return false;
    }

    public java.util.Set getMgf1Digests() {
        return null;
    }

    public boolean isMgf1DigestsSpecified() {
        return false;
    }

    public java.lang.String[] getEncryptionPaddings() {
        return null;
    }

    public java.lang.String[] getSignaturePaddings() {
        return null;
    }

    public java.lang.String[] getBlockModes() {
        return null;
    }

    public boolean isRandomizedEncryptionRequired() {
        return false;
    }

    public boolean isUserAuthenticationRequired() {
        return false;
    }

    public boolean isUserConfirmationRequired() {
        return false;
    }

    public int getUserAuthenticationValidityDurationSeconds() {
        return 0;
    }

    public int getUserAuthenticationType() {
        return 0;
    }

    public boolean isUserPresenceRequired() {
        return false;
    }

    public byte[] getAttestationChallenge() {
        return null;
    }

    public boolean isDevicePropertiesAttestationIncluded() {
        return false;
    }

    public boolean isUserAuthenticationValidWhileOnBody() {
        return false;
    }

    public boolean isInvalidatedByBiometricEnrollment() {
        return false;
    }

    public boolean isStrongBoxBacked() {
        return false;
    }

    public boolean isUnlockedDeviceRequired() {
        return false;
    }

    public int getMaxUsageCount() {
        return 0;
    }

    public java.lang.String getAttestKeyAlias() {
        return null;
    }

    public static final class Builder {

        public Builder() {
        }

        public Builder(java.lang.String a0, int a1) {
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setKeySize(int a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setAlgorithmParameterSpec(java.security.spec.AlgorithmParameterSpec a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setCertificateSubject(javax.security.auth.x500.X500Principal a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setCertificateSerialNumber(java.math.BigInteger a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setCertificateNotBefore(java.util.Date a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setCertificateNotAfter(java.util.Date a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setKeyValidityStart(java.util.Date a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setKeyValidityEnd(java.util.Date a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setKeyValidityForOriginationEnd(java.util.Date a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setKeyValidityForConsumptionEnd(java.util.Date a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setDigests(java.lang.String[] a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setMgf1Digests(java.lang.String[] a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setEncryptionPaddings(java.lang.String[] a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setSignaturePaddings(java.lang.String[] a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setBlockModes(java.lang.String[] a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setRandomizedEncryptionRequired(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setUserAuthenticationRequired(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setUserConfirmationRequired(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setUserAuthenticationValidityDurationSeconds(int a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setUserAuthenticationParameters(int a0, int a1) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setUserPresenceRequired(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setAttestationChallenge(byte[] a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setDevicePropertiesAttestationIncluded(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setUserAuthenticationValidWhileOnBody(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setInvalidatedByBiometricEnrollment(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setIsStrongBoxBacked(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setUnlockedDeviceRequired(boolean a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setMaxUsageCount(int a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec.Builder setAttestKeyAlias(java.lang.String a0) {
            return this;
        }

        public android.security.keystore.KeyGenParameterSpec build() {
            return new android.security.keystore.KeyGenParameterSpec();
        }
    }
}
