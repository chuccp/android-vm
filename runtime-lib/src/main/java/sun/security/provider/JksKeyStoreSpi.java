package sun.security.provider;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.Key;
import java.security.KeyStoreException;
import java.security.KeyStoreSpi;
import java.security.NoSuchAlgorithmException;
import java.security.UnrecoverableKeyException;
import java.security.cert.Certificate;
import java.security.cert.CertificateException;
import java.security.cert.CertificateFactory;
import java.util.Collections;
import java.util.Date;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.Map;
import javax.crypto.SecretKey;
import javax.crypto.spec.SecretKeySpec;

/**
 * 可落盘的 JKS 兼容 KeyStoreSpi（供 KeyStore.getDefaultType()="jks" 使用）。
 *
 * <p>支撑依赖标准 Java KeyStore 文件的应用（例如 URS 在 AndroidKeyStore 不可用时的
 * 本地 AES 密钥库回退）。文件格式是本 VM 自洽的简洁二进制格式；证书链支持 X.509
 * 解析，密钥以算法名 + 编码字节保存，SecretKey 读取时重建为 SecretKeySpec。
 */
public final class JksKeyStoreSpi extends KeyStoreSpi {
    private static final int MAGIC = 0x4E564D4B; // "NVMK"
    private static final int VERSION = 1;

    private static final class Entry {
        Key key;
        byte[] rawKey;
        String rawKeyAlgorithm;
        Certificate[] chain;
        Certificate certificate;
    }

    private final Map<String, Entry> entries = new HashMap<>();

    @Override
    public Key engineGetKey(String alias, char[] password)
            throws NoSuchAlgorithmException, UnrecoverableKeyException {
        Entry e = entries.get(alias);
        if (e == null) return null;
        if (e.key != null) {
            if (e.key instanceof SecretKeySpec) {
                byte[] enc = e.key.getEncoded();
                String alg = e.key.getAlgorithm();
                if (enc != null && alg != null) {
                    return new SecretKeySpec(enc, 0, enc.length, alg);
                }
            }
            return e.key;
        }
        if (e.rawKey != null) {
            String alg = e.rawKeyAlgorithm != null ? e.rawKeyAlgorithm : "RAW";
            return new SecretKeySpec(e.rawKey, 0, e.rawKey.length, alg);
        }
        return null;
    }

    @Override
    public Certificate[] engineGetCertificateChain(String alias) {
        Entry e = entries.get(alias);
        return e == null ? null : e.chain;
    }

    @Override
    public Certificate engineGetCertificate(String alias) {
        Entry e = entries.get(alias);
        if (e == null) return null;
        if (e.certificate != null) return e.certificate;
        if (e.chain != null && e.chain.length > 0) return e.chain[0];
        return null;
    }

    @Override
    public Date engineGetCreationDate(String alias) {
        Entry e = entries.get(alias);
        return e == null ? null : new Date();
    }

    @Override
    public void engineSetKeyEntry(String alias, Key key, char[] password, Certificate[] chain)
            throws KeyStoreException {
        if (alias == null) throw new KeyStoreException("null alias");
        if (key == null) throw new KeyStoreException("null key");
        Entry e = new Entry();
        e.key = key;
        e.chain = chain;
        entries.put(alias, e);
    }

    @Override
    public void engineSetKeyEntry(String alias, byte[] key, Certificate[] chain)
            throws KeyStoreException {
        if (alias == null) throw new KeyStoreException("null alias");
        if (key == null) throw new KeyStoreException("null key");
        Entry e = new Entry();
        e.rawKey = key;
        e.rawKeyAlgorithm = "RAW";
        e.chain = chain;
        entries.put(alias, e);
    }

    @Override
    public void engineSetCertificateEntry(String alias, Certificate cert)
            throws KeyStoreException {
        if (alias == null) throw new KeyStoreException("null alias");
        if (cert == null) throw new KeyStoreException("null cert");
        Entry e = new Entry();
        e.certificate = cert;
        entries.put(alias, e);
    }

    @Override
    public void engineDeleteEntry(String alias) throws KeyStoreException {
        entries.remove(alias);
    }

    @Override
    public Enumeration<String> engineAliases() {
        return Collections.enumeration(entries.keySet());
    }

    @Override
    public boolean engineContainsAlias(String alias) {
        return entries.containsKey(alias);
    }

    @Override
    public int engineSize() {
        return entries.size();
    }

    @Override
    public boolean engineIsKeyEntry(String alias) {
        Entry e = entries.get(alias);
        return e != null && (e.key != null || e.rawKey != null);
    }

    @Override
    public boolean engineIsCertificateEntry(String alias) {
        Entry e = entries.get(alias);
        return e != null && e.certificate != null && e.key == null && e.rawKey == null;
    }

    @Override
    public String engineGetCertificateAlias(Certificate cert) {
        if (cert == null) return null;
        for (Map.Entry<String, Entry> it : entries.entrySet()) {
            Entry e = it.getValue();
            if (e.certificate != null && e.certificate.equals(cert)) return it.getKey();
            if (e.chain != null) {
                for (Certificate c : e.chain) {
                    if (c != null && c.equals(cert)) return it.getKey();
                }
            }
        }
        return null;
    }

    private static void writeBytes(DataOutputStream out, byte[] data) throws IOException {
        if (data == null) {
            out.writeInt(-1);
        } else {
            out.writeInt(data.length);
            out.write(data, 0, data.length);
        }
    }

    private static byte[] readBytes(DataInputStream in) throws IOException {
        int len = in.readInt();
        if (len < 0) return null;
        if (len > 16 * 1024 * 1024) throw new IOException("keystore field too large");
        byte[] data = new byte[len];
        in.readFully(data, 0, len);
        return data;
    }

    @Override
    public void engineStore(OutputStream stream, char[] password) throws IOException {
        if (stream == null) throw new IOException("null stream");
        DataOutputStream out = new DataOutputStream(stream);
        out.writeInt(MAGIC);
        out.writeInt(VERSION);
        out.writeInt(entries.size());
        for (Map.Entry<String, Entry> it : entries.entrySet()) {
            Entry e = it.getValue();
            out.writeUTF(it.getKey());
            if (e.key != null || e.rawKey != null) {
                out.writeByte(1);
                if (e.key != null) {
                    byte[] enc = e.key.getEncoded();
                    out.writeUTF(e.key.getAlgorithm() != null ? e.key.getAlgorithm() : "RAW");
                    writeBytes(out, enc);
                } else {
                    out.writeUTF(e.rawKeyAlgorithm != null ? e.rawKeyAlgorithm : "RAW");
                    writeBytes(out, e.rawKey);
                }
                int chainLen = e.chain == null ? 0 : e.chain.length;
                out.writeInt(chainLen);
                for (int i = 0; i < chainLen; i++) {
                    Certificate c = e.chain[i];
                    if (c == null) {
                        out.writeUTF("");
                        writeBytes(out, null);
                    } else {
                        out.writeUTF(c.getType());
                        try {
                            writeBytes(out, c.getEncoded());
                        } catch (java.security.cert.CertificateEncodingException ex) {
                            throw new IOException("bad certificate: " + ex);
                        }
                    }
                }
            } else {
                out.writeByte(2);
                Certificate c = e.certificate;
                out.writeUTF(c != null ? c.getType() : "");
                try {
                    writeBytes(out, c != null ? c.getEncoded() : null);
                } catch (java.security.cert.CertificateEncodingException ex) {
                    throw new IOException("bad certificate: " + ex);
                }
            }
        }
        out.flush();
    }

    private static Certificate decodeCertificate(String type, byte[] encoded)
            throws IOException {
        if (encoded == null) return null;
        try {
            CertificateFactory cf = CertificateFactory.getInstance(
                    (type == null || type.length() == 0) ? "X.509" : type);
            return cf.generateCertificate(new java.io.ByteArrayInputStream(encoded));
        } catch (CertificateException | RuntimeException ex) {
            throw new IOException("bad certificate: " + ex);
        }
    }

    @Override
    public void engineLoad(InputStream stream, char[] password) throws IOException {
        entries.clear();
        if (stream == null) return;
        DataInputStream in = new DataInputStream(stream);
        int magic = in.readInt();
        int version = in.readInt();
        if (magic != MAGIC || version != VERSION) {
            throw new IOException("unsupported keystore format");
        }
        int count = in.readInt();
        if (count < 0 || count > 100000) throw new IOException("bad keystore entry count");
        for (int i = 0; i < count; i++) {
            String alias = in.readUTF();
            int kind = in.readByte();
            Entry e = new Entry();
            if (kind == 1) {
                String alg = in.readUTF();
                byte[] keyBytes = readBytes(in);
                if (keyBytes != null) {
                    e.rawKey = keyBytes;
                    e.rawKeyAlgorithm = alg;
                }
                int chainLen = in.readInt();
                if (chainLen > 0 && chainLen < 1024) {
                    Certificate[] chain = new Certificate[chainLen];
                    for (int c = 0; c < chainLen; c++) {
                        String type = in.readUTF();
                        byte[] enc = readBytes(in);
                        chain[c] = decodeCertificate(type, enc);
                    }
                    e.chain = chain;
                } else if (chainLen != 0) {
                    throw new IOException("bad certificate chain length");
                }
            } else if (kind == 2) {
                String type = in.readUTF();
                byte[] enc = readBytes(in);
                e.certificate = decodeCertificate(type, enc);
            } else {
                throw new IOException("bad keystore entry kind");
            }
            entries.put(alias, e);
        }
    }
}
