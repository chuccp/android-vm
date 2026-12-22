package javax.net.ssl;

import java.io.ByteArrayOutputStream;
import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * X.509 DER/PEM 解码器（CertificateFactory X.509 通用语义）。
 *
 * <p>解析 RFC 5280 证书的公开结构（序列号、颁发者/主体 DN、有效期、SPKI、
 * 扩展 SAN/KeyUsage/BasicConstraints），输出 {@link BridgedX509Certificate}
 * 视图；不含签名/链校验（校验由调用方通过 verify()/TrustManager 完成）。
 */
public final class BridgedX509Decoder {
    private BridgedX509Decoder() {
    }

    public static X509Certificate decodePemOrDer(byte[] data) throws CertificateException {
        if (data == null || data.length == 0) {
            throw new CertificateException("empty certificate stream");
        }
        byte[] der = extractFirstDer(data);
        return decodeDer(der);
    }

    public static List<X509Certificate> decodeAllPemOrDer(byte[] data)
            throws CertificateException {
        List<X509Certificate> out = new ArrayList<>();
        if (data == null || data.length == 0) return out;
        int pos = 0;
        while (pos < data.length) {
            while (pos < data.length && (data[pos] == 0 || Character.isWhitespace((char) (data[pos] & 0xff)))) {
                pos++;
            }
            if (pos >= data.length) break;
            if (startsWithPem(data, pos)) {
                int end = indexOfPemEnd(data, pos);
                if (end < 0) throw new CertificateException("unterminated PEM block");
                out.add(decodeDer(extractFirstDer(slice(data, pos, end))));
                pos = end + 1;
            } else {
                Tlv outer = new Reader(data, pos, data.length).read();
                out.add(decodeDer(slice(data, outer.start, outer.end)));
                pos = outer.end;
            }
        }
        return out;
    }

    static X509Certificate decodeDer(byte[] der) throws CertificateException {
        try {
            return new CertParser(der).parse();
        } catch (CertificateException e) {
            throw e;
        } catch (Throwable t) {
            throw new CertificateException("malformed X.509 certificate: " + t, t);
        }
    }

    private static byte[] extractFirstDer(byte[] data) throws CertificateException {
        int pos = 0;
        // Skip leading text/whitespace before PEM or DER.
        int begin = indexOfPemBegin(data);
        if (begin >= 0) {
            int headerEnd = indexOfByte(data, (byte) '\n', begin);
            if (headerEnd < 0) throw new CertificateException("bad PEM header");
            int end = indexOfPemEnd(data, headerEnd);
            if (end < 0) throw new CertificateException("unterminated PEM block");
            String body = new String(data, headerEnd + 1, end - (headerEnd + 1), StandardCharsets.US_ASCII);
            body = body.replaceAll("\\s+", "");
            try {
                return android.util.Base64.decode(body, android.util.Base64.DEFAULT);
            } catch (Throwable t) {
                throw new CertificateException("bad PEM base64", t);
            }
        }
        while (pos < data.length && data[pos] == 0) pos++;
        if (pos >= data.length) throw new CertificateException("empty certificate");
        return slice(data, pos, data.length);
    }

    private static int indexOfPemBegin(byte[] data) {
        String s = new String(data, StandardCharsets.ISO_8859_1);
        return s.indexOf("-----BEGIN CERTIFICATE-----");
    }

    private static boolean startsWithPem(byte[] data, int pos) {
        return pos + 27 <= data.length && indexOfPemBegin(slice(data, pos, data.length)) == 0;
    }

    private static int indexOfPemEnd(byte[] data, int from) {
        String s = new String(data, from, data.length - from, StandardCharsets.ISO_8859_1);
        int idx = s.indexOf("-----END CERTIFICATE-----");
        return idx < 0 ? -1 : from + idx + 25;
    }

    private static int indexOfByte(byte[] data, byte b, int from) {
        for (int i = from; i < data.length; i++) if (data[i] == b) return i;
        return -1;
    }

    private static byte[] slice(byte[] src, int start, int end) {
        byte[] out = new byte[end - start];
        System.arraycopy(src, start, out, 0, out.length);
        return out;
    }

    // ---- DER TLV ----

    private static final class Tlv {
        final byte[] src;
        final int tag;
        final int start;
        final int valueStart;
        final int end;

        Tlv(byte[] src, int tag, int start, int valueStart, int end) {
            this.src = src;
            this.tag = tag;
            this.start = start;
            this.valueStart = valueStart;
            this.end = end;
        }

        int length() {
            return end - valueStart;
        }

        byte[] raw() {
            return slice(src, start, end);
        }

        byte[] value() {
            return slice(src, valueStart, end);
        }

        Reader children() {
            return new Reader(src, valueStart, end);
        }
    }

    private static final class Reader {
        final byte[] src;
        int pos;
        final int limit;

        Reader(byte[] src, int pos, int limit) {
            this.src = src;
            this.pos = pos;
            this.limit = limit;
        }

        boolean hasMore() {
            return pos < limit;
        }

        int peekTag() {
            return pos < limit ? src[pos] & 0xff : -1;
        }

        Tlv read() throws CertificateException {
            if (pos >= limit) throw new CertificateException("unexpected DER end");
            int start = pos;
            int tag = src[pos++] & 0xff;
            if (pos >= limit) throw new CertificateException("truncated DER length");
            int first = src[pos++] & 0xff;
            int len;
            if ((first & 0x80) == 0) {
                len = first;
            } else {
                int n = first & 0x7f;
                if (n == 0 || n > 4 || pos + n > limit) {
                    throw new CertificateException("unsupported DER length");
                }
                len = 0;
                for (int i = 0; i < n; i++) len = (len << 8) | (src[pos++] & 0xff);
            }
            int valueStart = pos;
            int end = valueStart + len;
            if (len < 0 || end > limit || end < valueStart) {
                throw new CertificateException("DER element exceeds buffer");
            }
            pos = end;
            return new Tlv(src, tag, start, valueStart, end);
        }

        Tlv nextOptional(int expectedTag) throws CertificateException {
            if (hasMore() && peekTag() == expectedTag) return read();
            return null;
        }
    }

    // ---- X.509 structure ----

    private static final class CertParser {
        final Tlv outer;
        final byte[] der;

        CertParser(byte[] der) throws CertificateException {
            this.der = der;
            Reader r = new Reader(der, 0, der.length);
            this.outer = r.read();
            if (outer.tag != 0x30) throw new CertificateException("certificate is not SEQUENCE");
        }

        X509Certificate parse() throws CertificateException {
            Reader top = outer.children();
            Tlv tbs = top.read();
            Tlv sigAlg = top.read();
            Tlv sigBits = top.read();
            if (tbs.tag != 0x30 || sigAlg.tag != 0x30) {
                throw new CertificateException("bad certificate structure");
            }
            String[] sigInfo = parseAlgId(sigAlg);
            byte[] signature = bitString(sigBits);

            Reader t = tbs.children();
            int version = 1;
            Tlv first = t.read();
            if (first.tag == 0xa0) {
                Tlv v = first.children().read();
                version = new BigInteger(v.value()).intValue() + 1;
            } else {
                // rewind not supported: handle serial=first below
            }
            Tlv serialTlv = (first.tag == 0xa0) ? t.read() : first;
            BigInteger serial = new BigInteger(serialTlv.value());
            t.read(); // signature AlgorithmIdentifier inside TBS
            Tlv issuerTlv = t.read();
            Tlv validityTlv = t.read();
            Tlv subjectTlv = t.read();
            Tlv spkiTlv = t.read();
            String issuer = decodeName(issuerTlv);
            String subject = decodeName(subjectTlv);
            Reader v = validityTlv.children();
            long notBefore = decodeTime(v.read());
            long notAfter = decodeTime(v.read());
            Reader spki = spkiTlv.children();
            Tlv keyAlgTlv = spki.read();
            Tlv keyBits = spki.read();
            String keyAlgOid = parseAlgId(keyAlgTlv)[1];
            String keyAlgorithm = keyAlgName(keyAlgOid);
            byte[] keyEncoded = spkiTlv.raw();

            List<List<?>> sans = new ArrayList<>();
            int keyUsageBits = 0;
            int basicConstraints = -1;

            boolean more = true;
            while (more && t.hasMore()) {
                int tag = t.peekTag();
                if (tag == 0x81 || tag == 0x82 || tag == 0xa1 || tag == 0xa2) {
                    t.read();
                    continue;
                }
                if (tag == 0xa3) {
                    Tlv wrap = t.read();
                    Tlv exts = wrap.children().read();
                    if (exts.tag == 0x30) {
                        Reader er = exts.children();
                        while (er.hasMore()) {
                            Tlv ext = er.read();
                            Reader e = ext.children();
                            String oid = decodeOid(e.read());
                            int nextTag = e.peekTag();
                            if (nextTag == 0x01) e.read();
                            Tlv val = e.read();
                            byte[] extVal = val.value();
                            if ("2.5.29.17".equals(oid)) {
                                parseSan(extVal, sans);
                            } else if ("2.5.29.15".equals(oid)) {
                                keyUsageBits = parseKeyUsage(extVal);
                            } else if ("2.5.29.19".equals(oid)) {
                                basicConstraints = parseBasicConstraints(extVal);
                            }
                        }
                    }
                } else {
                    more = false;
                }
            }

            return new BridgedX509Certificate(subject, issuer, sans,
                    keyAlgorithm, keyEncoded, serial, notBefore, notAfter,
                    sigInfo[0], sigInfo[1], der, keyUsageBits, basicConstraints,
                    tbs.raw(), signature);
        }
    }

    private static String[] parseAlgId(Tlv algId) throws CertificateException {
        Reader r = algId.children();
        String oid = decodeOid(r.read());
        return new String[] {sigAlgName(oid), oid};
    }

    private static void parseSan(byte[] extVal, List<List<?>> out) throws CertificateException {
        Tlv seq = new Reader(extVal, 0, extVal.length).read();
        Reader r = seq.children();
        while (r.hasMore()) {
            Tlv gn = r.read();
            int type = -1;
            String value = null;
            if (gn.tag == 0x82) { // dNSName
                type = 2;
                value = new String(gn.value(), StandardCharsets.US_ASCII);
            } else if (gn.tag == 0x87) { // iPAddress
                type = 7;
                value = formatIp(gn.value());
            } else if (gn.tag == 0x81) { // rfc822Name
                type = 1;
                value = new String(gn.value(), StandardCharsets.US_ASCII);
            } else if (gn.tag == 0x86) { // URI
                type = 6;
                value = new String(gn.value(), StandardCharsets.US_ASCII);
            }
            if (type >= 0 && value != null) {
                List<Object> entry = new ArrayList<>(2);
                entry.add(Integer.valueOf(type));
                entry.add(value);
                out.add(entry);
            }
        }
    }

    private static String formatIp(byte[] b) {
        if (b.length == 4) {
            return (b[0] & 0xff) + "." + (b[1] & 0xff) + "." + (b[2] & 0xff) + "." + (b[3] & 0xff);
        }
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i + 1 < b.length; i += 2) {
            if (sb.length() > 0) sb.append(':');
            sb.append(Integer.toHexString(((b[i] & 0xff) << 8) | (b[i + 1] & 0xff)));
        }
        return sb.toString();
    }

    private static int parseKeyUsage(byte[] extVal) throws CertificateException {
        Tlv bits = new Reader(extVal, 0, extVal.length).read();
        int unused = bits.src[bits.valueStart] & 0xff;
        int n = bits.length() - 1;
        if (n <= 0) return 0;
        int mask = 0;
        int totalBits = n * 8 - unused;
        for (int i = 0; i < totalBits && i < 9; i++) {
            int b = bits.src[bits.valueStart + 1 + (i / 8)] & 0xff;
            if ((b & (0x80 >> (i % 8))) != 0) mask |= (1 << i);
        }
        return mask;
    }

    private static int parseBasicConstraints(byte[] extVal) throws CertificateException {
        Tlv seq = new Reader(extVal, 0, extVal.length).read();
        Reader r = seq.children();
        boolean ca = false;
        int pathLen = -1;
        if (r.hasMore() && r.peekTag() == 0x01) {
            Tlv b = r.read();
            ca = b.length() > 0 && b.src[b.valueStart] != 0;
        }
        if (r.hasMore() && r.peekTag() == 0x02) {
            pathLen = new BigInteger(r.read().value()).intValue();
        }
        if (!ca) return -1;
        return pathLen >= 0 ? pathLen : Integer.MAX_VALUE;
    }

    private static byte[] bitString(Tlv tlv) throws CertificateException {
        if (tlv.tag != 0x03 || tlv.length() < 1) {
            throw new CertificateException("expected BIT STRING");
        }
        return slice(tlv.src, tlv.valueStart + 1, tlv.end);
    }

    private static String decodeOid(Tlv tlv) throws CertificateException {
        if (tlv.tag != 0x06 || tlv.length() == 0) throw new CertificateException("expected OID");
        byte[] b = tlv.value();
        StringBuilder sb = new StringBuilder();
        long first = (b[0] & 0xff);
        if (first < 40) {
            sb.append("0.").append(first);
        } else if (first < 80) {
            sb.append("1.").append(first - 40);
        } else {
            sb.append("2.").append(first - 80);
        }
        long value = 0;
        for (int i = 1; i < b.length; i++) {
            int v = b[i] & 0xff;
            value = (value << 7) | (v & 0x7f);
            if ((v & 0x80) == 0) {
                sb.append('.').append(value);
                value = 0;
            }
        }
        return sb.toString();
    }

    private static String decodeName(Tlv name) throws CertificateException {
        Reader rdns = name.children();
        StringBuilder sb = new StringBuilder();
        while (rdns.hasMore()) {
            Tlv rdn = rdns.read();
            Reader atvs = rdn.children();
            while (atvs.hasMore()) {
                Tlv atv = atvs.read();
                Reader p = atv.children();
                String oid = decodeOid(p.read());
                Tlv val = p.read();
                String text = decodeDirectoryString(val);
                if (sb.length() > 0) sb.append(", ");
                sb.append(shortAttrName(oid)).append('=').append(text);
            }
        }
        return sb.toString();
    }

    private static String shortAttrName(String oid) {
        switch (oid) {
            case "2.5.4.3": return "CN";
            case "2.5.4.6": return "C";
            case "2.5.4.7": return "L";
            case "2.5.4.8": return "ST";
            case "2.5.4.10": return "O";
            case "2.5.4.11": return "OU";
            case "1.2.840.113549.1.9.1": return "EMAILADDRESS";
            default: return oid;
        }
    }

    private static String decodeDirectoryString(Tlv tlv) {
        byte[] v = tlv.value();
        if (tlv.tag == 0x1e) { // BMPString
            return new String(v, StandardCharsets.UTF_16BE);
        }
        return new String(v, StandardCharsets.UTF_8);
    }

    private static long decodeTime(Tlv tlv) throws CertificateException {
        String s = new String(tlv.value(), StandardCharsets.US_ASCII).trim();
        int year, month, day, hour, minute, second = 0;
        try {
            if (tlv.tag == 0x17) { // UTCTime YYMMDDHHMMSSZ
                int yy = Integer.parseInt(s.substring(0, 2));
                year = yy >= 50 ? 1900 + yy : 2000 + yy;
                month = Integer.parseInt(s.substring(2, 4));
                day = Integer.parseInt(s.substring(4, 6));
                hour = Integer.parseInt(s.substring(6, 8));
                minute = Integer.parseInt(s.substring(8, 10));
                if (s.length() >= 12 && Character.isDigit(s.charAt(10))) {
                    second = Integer.parseInt(s.substring(10, 12));
                }
            } else if (tlv.tag == 0x18) { // GeneralizedTime YYYYMMDDHHMMSSZ
                year = Integer.parseInt(s.substring(0, 4));
                month = Integer.parseInt(s.substring(4, 6));
                day = Integer.parseInt(s.substring(6, 8));
                hour = Integer.parseInt(s.substring(8, 10));
                minute = Integer.parseInt(s.substring(10, 12));
                second = Integer.parseInt(s.substring(12, 14));
            } else {
                throw new CertificateException("unsupported time tag " + tlv.tag);
            }
        } catch (RuntimeException e) {
            throw new CertificateException("malformed certificate time: " + s, e);
        }
        return daysFromCivil(year, month, day) * 86400000L
                + hour * 3600000L + minute * 60000L + second * 1000L;
    }

    private static long daysFromCivil(int y, int m, int d) {
        y -= m <= 2 ? 1 : 0;
        long era = (y >= 0 ? y : y - 399) / 400;
        long yoe = y - era * 400;
        long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }

    private static String sigAlgName(String oid) {
        switch (oid) {
            case "1.2.840.113549.1.1.4": return "MD5withRSA";
            case "1.2.840.113549.1.1.5": return "SHA1withRSA";
            case "1.2.840.113549.1.1.11": return "SHA256withRSA";
            case "1.2.840.113549.1.1.12": return "SHA384withRSA";
            case "1.2.840.113549.1.1.13": return "SHA512withRSA";
            case "1.2.840.113549.1.1.10": return "RSASSA-PSS";
            case "1.2.840.10045.4.1": return "SHA1withECDSA";
            case "1.2.840.10045.4.3.2": return "SHA256withECDSA";
            case "1.2.840.10045.4.3.3": return "SHA384withECDSA";
            case "1.2.840.10045.4.3.4": return "SHA512withECDSA";
            case "1.3.101.112": return "Ed25519";
            default: return oid;
        }
    }

    private static String keyAlgName(String oid) {
        switch (oid) {
            case "1.2.840.113549.1.1.1":
            case "1.2.840.113549.1.1.10": return "RSA";
            case "1.2.840.10045.2.1": return "EC";
            case "1.3.101.112": return "Ed25519";
            default: return oid;
        }
    }
}
