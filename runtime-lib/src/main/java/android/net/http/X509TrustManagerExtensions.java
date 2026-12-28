package android.net.http;

import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Collection;
import java.util.List;
import java.util.Locale;
import javax.net.ssl.X509TrustManager;

/**
 * AOSP 语义的信任链清理入口：先委托 X509TrustManager 校验链，再校验主机名，
 * 返回清理后的证书链（OkHttp AndroidCertificateChainCleaner.clean 依赖其非空结果）。
 * 宿主 TLS 栈已完成字节级链校验，这里补齐 Android 侧的主机名匹配（SAN / CN）。
 */
public class X509TrustManagerExtensions {
    private final X509TrustManager mTm;

    public X509TrustManagerExtensions(X509TrustManager tm) {
        if (tm == null) {
            throw new IllegalArgumentException("tm == null");
        }
        mTm = tm;
    }

    public List<X509Certificate> checkServerTrusted(X509Certificate[] chain,
            String authType, String host) throws CertificateException {
        if (chain == null || chain.length == 0) {
            throw new IllegalArgumentException("chain is empty");
        }
        if (authType == null || authType.isEmpty()) {
            throw new IllegalArgumentException("authType is empty");
        }
        if (host == null) {
            throw new IllegalArgumentException("host is null");
        }
        try {
            if (mTm != null) {
                mTm.checkServerTrusted(chain, authType);
            }
            boolean matched = matchesHostname(host, chain[0]);
            try {
                android.util.Log.i("NestVmCert",
                        "checkServerTrusted host=" + host + " auth=" + authType
                                + " matched=" + matched + " subject="
                                + chain[0].getSubjectX500Principal().getName()
                                + " sans=" + chain[0].getSubjectAlternativeNames());
            } catch (Throwable ignored) {
            }
            if (!matched) {
                throw new CertificateException("Hostname " + host + " not verified");
            }
        } catch (Throwable t) {
            try {
                android.util.Log.i("NestVmCert",
                        "checkServerTrusted FAIL host=" + host + " tm="
                                + (mTm == null ? "null" : mTm.getClass().getName())
                                + " err=" + t, t);
            } catch (Throwable ignored) {
            }
            if (t instanceof CertificateException) throw (CertificateException) t;
            throw new CertificateException(t);
        }
        List<X509Certificate> result = new ArrayList<X509Certificate>(chain.length);
        for (int i = 0; i < chain.length; i++) {
            result.add(chain[i]);
        }
        return result;
    }

    public boolean isUserAddedCertificate(X509Certificate cert) {
        return false;
    }

    public boolean isSameTrustConfiguration(String hostname1, String hostname2) {
        if (hostname1 == null) return hostname2 == null;
        return hostname1.equalsIgnoreCase(hostname2);
    }

    private static boolean matchesHostname(String host, X509Certificate cert) {
        String h = host.trim();
        if (h.startsWith("[") && h.endsWith("]")) {
            h = h.substring(1, h.length() - 1);
        }
        while (h.endsWith(".")) {
            h = h.substring(0, h.length() - 1);
        }
        h = h.toLowerCase(Locale.US);
        boolean ip = isIpLiteral(h);
        try {
            Collection<List<?>> sans = cert.getSubjectAlternativeNames();
            if (sans != null) {
                for (List<?> entry : sans) {
                    if (entry == null || entry.size() < 2) continue;
                    Object typeObj = entry.get(0);
                    Object valObj = entry.get(1);
                    if (!(typeObj instanceof Number) || valObj == null) continue;
                    int type = ((Number) typeObj).intValue();
                    String val = String.valueOf(valObj).trim().toLowerCase(Locale.US);
                    if (ip) {
                        if (type == 7 && ipEquals(h, val)) return true;
                    } else if (type == 2 && dnsMatches(h, val)) {
                        return true;
                    }
                }
            }
            if (!ip) {
                // 无 dNSName SAN 时回退 CN（RFC 2818）。
                String cn = extractCn(cert.getSubjectX500Principal().getName());
                if (cn != null && dnsMatches(h, cn.trim().toLowerCase(Locale.US))) {
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return false;
    }

    private static boolean isIpLiteral(String s) {
        if (s.indexOf(':') >= 0) return true;
        int dots = 0;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == '.') {
                dots++;
            } else if (c < '0' || c > '9') {
                return false;
            }
        }
        return dots == 3;
    }

    private static boolean ipEquals(String a, String b) {
        return a.equals(b);
    }

    // RFC 2818/6125 通配符：仅最左标签可含单个 '*'，且只匹配一个标签。
    private static boolean dnsMatches(String host, String pattern) {
        if (host.equals(pattern)) return true;
        int star = pattern.indexOf('*');
        if (star < 0) return false;
        if (pattern.indexOf('*', star + 1) >= 0) return false;
        if (star != 0 && pattern.charAt(star - 1) != '.') return false;
        String prefix = pattern.substring(0, star);
        String suffix = pattern.substring(star + 1);
        if (host.length() <= prefix.length() + suffix.length()) return false;
        if (!host.startsWith(prefix) || !host.endsWith(suffix)) return false;
        String matched = host.substring(prefix.length(),
                host.length() - suffix.length());
        return matched.length() > 0 && matched.indexOf('.') < 0;
    }

    private static String extractCn(String dn) {
        if (dn == null) return null;
        String[] parts = dn.split(",");
        for (int i = 0; i < parts.length; i++) {
            String p = parts[i].trim();
            if (p.regionMatches(true, 0, "CN=", 0, 3)) {
                return p.substring(3);
            }
        }
        return null;
    }
}
