package javax.net.ssl;

import android.util.Base64;

import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.security.cert.Certificate;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * 宿主 TLS 证书投影解码器：cert=/cert_san= 文本行 -> BridgedX509Certificate[]。
 * 同时登记 subject DN -> SPKI 映射，供投影证书的 verify(PublicKey) 做
 * 签发者公钥匹配（真实链签名校验已由宿主 TLS 栈完成）。
 */
final class BridgedCertificateCodec {
    private BridgedCertificateCodec() {
    }

    static Certificate[] decodeFromMetadata(String metadata) {
        if (metadata == null || metadata.isEmpty()) return new Certificate[0];
        Map<String, List<String>> lines = new HashMap<>();
        String[] rawLines = metadata.split("\n");
        for (String line : rawLines) {
            int eq = line.indexOf('=');
            if (eq <= 0) continue;
            String key = line.substring(0, eq);
            String value = line.substring(eq + 1);
            List<String> values = lines.get(key);
            if (values == null) {
                values = new ArrayList<>();
                lines.put(key, values);
            }
            values.add(value);
        }
        return decodeCertRecords(lines);
    }

    static Certificate[] decodeCertRecords(Map<String, List<String>> lines) {
        Map<Integer, List<List<?>>> chainSans = new HashMap<>();
        List<String> certSanLines = lines.get("cert_san");
        if (certSanLines != null) {
            for (String item : certSanLines) {
                String[] f = item.split("\\|", 3);
                if (f.length < 3) continue;
                try {
                    int idx = Integer.parseInt(f[0]);
                    List<List<?>> list = chainSans.get(idx);
                    if (list == null) {
                        list = new ArrayList<>();
                        chainSans.put(idx, list);
                    }
                    List<Object> entry = new ArrayList<>(2);
                    entry.add(Integer.valueOf(Integer.parseInt(f[1])));
                    entry.add(decodeUtf8(f[2]));
                    list.add(entry);
                } catch (Throwable ignored) {
                }
            }
        }
        Map<Integer, Certificate> chainByIndex = new TreeMap<>();
        List<String> certLines = lines.get("cert");
        if (certLines != null) {
            for (String item : certLines) {
                String[] f = item.split("\\|", -1);
                if (f.length < 13) continue;
                try {
                    int idx = Integer.parseInt(f[0]);
                    List<List<?>> certSans = chainSans.get(idx);
                    if (certSans == null) certSans = new ArrayList<>();
                    byte[] der = f[12].isEmpty() ? new byte[0]
                            : Base64.decode(f[12], Base64.DEFAULT);
                    BigInteger serial = f[5].isEmpty() ? BigInteger.ZERO
                            : new BigInteger(f[5], 16);
                    long notBefore = f[6].isEmpty() ? 0L : Long.parseLong(f[6]);
                    long notAfter = f[7].isEmpty() ? 0L : Long.parseLong(f[7]);
                    int keyUsage = f[10].isEmpty() ? 0 : Integer.parseInt(f[10]);
                    int basicConstraints = f[11].isEmpty() ? -1 : Integer.parseInt(f[11]);
                    chainByIndex.put(idx, new BridgedX509Certificate(
                            decodeUtf8(f[1]), decodeUtf8(f[2]), certSans,
                            decodeUtf8(f[8]), hexToBytes(f[9]), serial,
                            notBefore, notAfter, decodeUtf8(f[3]), decodeUtf8(f[4]),
                            der, keyUsage, basicConstraints));
                } catch (Throwable ignored) {
                }
            }
        }
        Certificate[] out = chainByIndex.values().toArray(new Certificate[0]);
        for (Certificate c : out) {
            if (c instanceof BridgedX509Certificate) {
                BridgedX509Certificate cert = (BridgedX509Certificate) c;
                BridgedX509Certificate.registerIssuerKey(
                        cert.getSubjectDNString(), cert.getPublicKeyEncoded());
            }
        }
        return out;
    }

    private static String decodeUtf8(String b64) {
        if (b64 == null || b64.isEmpty()) return "";
        try {
            return new String(Base64.decode(b64, Base64.DEFAULT), StandardCharsets.UTF_8);
        } catch (Throwable ignored) {
            return "";
        }
    }

    static byte[] hexToBytes(String hex) {
        if (hex == null) return new byte[0];
        int n = hex.length() / 2;
        byte[] out = new byte[n];
        for (int i = 0; i < n; i++) {
            int hi = Character.digit(hex.charAt(i * 2), 16);
            int lo = Character.digit(hex.charAt(i * 2 + 1), 16);
            if (hi < 0 || lo < 0) return new byte[0];
            out[i] = (byte) ((hi << 4) | lo);
        }
        return out;
    }
}
