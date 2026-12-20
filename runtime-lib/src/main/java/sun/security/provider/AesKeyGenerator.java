package sun.security.provider;

import java.security.InvalidAlgorithmParameterException;
import java.security.SecureRandom;
import java.security.spec.AlgorithmParameterSpec;

import javax.crypto.KeyGeneratorSpi;
import javax.crypto.SecretKey;
import javax.crypto.spec.SecretKeySpec;

/** AES KeyGenerator (128/256-bit default 128; SecureRandom). */
public final class AesKeyGenerator extends KeyGeneratorSpi {
    private int keySize = 128;
    private SecureRandom random;

    @Override protected void engineInit(SecureRandom rnd) { this.random = rnd; }
    @Override protected void engineInit(AlgorithmParameterSpec params, SecureRandom rnd)
            throws InvalidAlgorithmParameterException {
        throw new InvalidAlgorithmParameterException("AES KeyGenerator does not accept params");
    }
    @Override protected void engineInit(int keysize, SecureRandom rnd) {
        if (keysize != 128 && keysize != 192 && keysize != 256) {
            throw new IllegalArgumentException("Invalid AES key size: " + keysize);
        }
        this.keySize = keysize;
        this.random = rnd;
    }
    @Override protected SecretKey engineGenerateKey() {
        SecureRandom rng = random;
        if (rng == null) rng = new SecureRandom();
        byte[] key = new byte[keySize / 8];
        rng.nextBytes(key);
        return new SecretKeySpec(key, "AES");
    }
}
