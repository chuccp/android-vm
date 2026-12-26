package javax.net.ssl;

import java.net.URL;
import java.net.HttpURLConnection;
import java.security.Principal;
import java.security.cert.X509Certificate;

public abstract
class HttpsURLConnection extends HttpURLConnection
{

    protected HttpsURLConnection(URL url) {
        super(url);
    }

    public abstract String getCipherSuite();

    public abstract java.security.cert.Certificate [] getLocalCertificates();

    public abstract java.security.cert.Certificate [] getServerCertificates()
            throws SSLPeerUnverifiedException;

    public Principal getPeerPrincipal()
            throws SSLPeerUnverifiedException {

        java.security.cert.Certificate[] certs = getServerCertificates();
        return ((X509Certificate)certs[0]).getSubjectX500Principal();
    }

    public Principal getLocalPrincipal() {

        java.security.cert.Certificate[] certs = getLocalCertificates();
        if (certs != null) {
            return ((X509Certificate)certs[0]).getSubjectX500Principal();
        } else {
            return null;
        }
    }

    private static HostnameVerifier defaultHostnameVerifier =
                                        new DefaultHostnameVerifier();

    private static class DefaultHostnameVerifier
            implements HostnameVerifier {
        @Override
        public boolean verify(String hostname, SSLSession session) {
            if (hostname == null || session == null) return false;
            try {
                java.security.cert.Certificate[] certs = session.getPeerCertificates();
                if (certs == null || certs.length == 0) return false;
                if (!(certs[0] instanceof X509Certificate)) return false;
                return verifyCertificate(hostname, (X509Certificate) certs[0]);
            } catch (Throwable ignored) {
                return false;
            }
        }

        // Android 默认 HostnameVerifier 语义（RFC 2818/6125）：
        // IP 字面量只匹配 iPAddress SAN；域名匹配 dNSName SAN（支持最左单标签
        // 通配），无 dNSName SAN 时回退证书 Subject CN。
        private static boolean verifyCertificate(String hostname, X509Certificate cert) {
            if (cert == null) return false;
            String host = hostname.trim();
            if (host.endsWith(".")) host = host.substring(0, host.length() - 1);
            if (host.length() == 0) return false;
            if (host.startsWith("[")) {
                if (!host.endsWith("]") || host.length() < 3) return false;
                host = host.substring(1, host.length() - 1);
            }
            String lower = host.toLowerCase(java.util.Locale.US);
            boolean isIp = isIpLiteral(lower);
            boolean hasDnsSan = false;
            try {
                java.util.Collection<java.util.List<?>> sans =
                        cert.getSubjectAlternativeNames();
                if (sans != null) {
                    for (java.util.List<?> entry : sans) {
                        if (entry == null || entry.size() < 2) continue;
                        Object typeObj = entry.get(0);
                        Object valueObj = entry.get(1);
                        if (!(typeObj instanceof Integer) || !(valueObj instanceof String)) {
                            continue;
                        }
                        int type = ((Integer) typeObj).intValue();
                        String value = (String) valueObj;
                        if (isIp) {
                            if (type == 7 && matchesIp(lower, value)) return true;
                        } else if (type == 2) {
                            hasDnsSan = true;
                            if (matchesDns(lower, value)) return true;
                        }
                    }
                }
            } catch (Throwable ignored) {
            }
            if (!isIp && !hasDnsSan) {
                String cn = commonNameFromDn(subjectDnOf(cert));
                if (cn != null && matchesDns(lower, cn)) return true;
            }
            return false;
        }

        private static String subjectDnOf(X509Certificate cert) {
            try {
                java.security.Principal p = cert.getSubjectDN();
                if (p != null && p.getName() != null) return p.getName();
            } catch (Throwable ignored) {
            }
            try {
                javax.security.auth.x500.X500Principal xp = cert.getSubjectX500Principal();
                if (xp != null) return xp.getName();
            } catch (Throwable ignored) {
            }
            return null;
        }

        private static boolean isIpLiteral(String host) {
            if (host.indexOf(':') >= 0) return true;
            if (host.length() == 0) return false;
            for (int i = 0; i < host.length(); i++) {
                char c = host.charAt(i);
                if ((c < '0' || c > '9') && c != '.') return false;
            }
            return true;
        }

        private static boolean matchesIp(String host, String san) {
            if (san == null) return false;
            String candidate = san.trim();
            if (candidate.startsWith("[") && candidate.endsWith("]") && candidate.length() >= 2) {
                candidate = candidate.substring(1, candidate.length() - 1);
            }
            return host.equalsIgnoreCase(candidate);
        }

        private static boolean matchesDns(String host, String pattern) {
            if (pattern == null) return false;
            String p = pattern.toLowerCase(java.util.Locale.US);
            if (p.endsWith(".")) p = p.substring(0, p.length() - 1);
            if (p.length() == 0 || p.startsWith(".") || p.endsWith("..")) return false;
            String h = host.endsWith(".") ? host : host + ".";
            String pp = p + ".";
            if (pp.indexOf('*') < 0) return h.equals(pp);
            if (!pp.startsWith("*.") || pp.indexOf('*', 1) != -1) return false;
            if (pp.equals("*.")) return false;
            String suffix = pp.substring(1);  // ".example.com."
            if (h.length() < pp.length() || !h.endsWith(suffix)) return false;
            int dot = h.lastIndexOf('.', h.length() - suffix.length() - 1);
            return dot == -1;
        }

        private static String commonNameFromDn(String dn) {
            if (dn == null) return null;
            int len = dn.length();
            int i = 0;
            while (i < len) {
                int start = i;
                while (i < len && dn.charAt(i) != ',' && dn.charAt(i) != ';') {
                    if (dn.charAt(i) == '\\') i++;
                    i++;
                }
                int end = i;
                if (start + 3 <= end
                        && (dn.charAt(start) == 'c' || dn.charAt(start) == 'C')
                        && (dn.charAt(start + 1) == 'n' || dn.charAt(start + 1) == 'N')
                        && dn.charAt(start + 2) == '='
                        && (start == 0 || dn.charAt(start - 1) == ',' || dn.charAt(start - 1) == ';')) {
                    return unescapeDnValue(dn.substring(start + 3, end));
                }
                i++;
            }
            return null;
        }

        private static String unescapeDnValue(String value) {
            if (value == null) return null;
            StringBuilder sb = new StringBuilder(value.length());
            boolean escaped = false;
            for (int i = 0; i < value.length(); i++) {
                char c = value.charAt(i);
                if (escaped) {
                    sb.append(c);
                    escaped = false;
                } else if (c == '\\') {
                    escaped = true;
                } else {
                    sb.append(c);
                }
            }
            return sb.toString().trim();
        }
    }

    protected HostnameVerifier hostnameVerifier = defaultHostnameVerifier;

    public static void setDefaultHostnameVerifier(HostnameVerifier v) {
        if (v == null) {
            throw new IllegalArgumentException(
                "no default HostnameVerifier specified");
        }

        SecurityManager sm = System.getSecurityManager();
        if (sm != null) {
            sm.checkPermission(new SSLPermission("setHostnameVerifier"));
        }
        defaultHostnameVerifier = v;
    }

    public static HostnameVerifier getDefaultHostnameVerifier() {
        return defaultHostnameVerifier;
    }

    public void setHostnameVerifier(HostnameVerifier v) {
        if (v == null) {
            throw new IllegalArgumentException(
                "no HostnameVerifier specified");
        }

        hostnameVerifier = v;
    }

    public HostnameVerifier getHostnameVerifier() {
        return hostnameVerifier;
    }

    private static SSLSocketFactory defaultSSLSocketFactory = null;

    private SSLSocketFactory sslSocketFactory = getDefaultSSLSocketFactory();

    public static void setDefaultSSLSocketFactory(SSLSocketFactory sf) {
        if (sf == null) {
            throw new IllegalArgumentException(
                "no default SSLSocketFactory specified");
        }

        SecurityManager sm = System.getSecurityManager();
        if (sm != null) {
            sm.checkSetFactory();
        }
        defaultSSLSocketFactory = sf;
    }

    public static SSLSocketFactory getDefaultSSLSocketFactory() {
        if (defaultSSLSocketFactory == null) {
            defaultSSLSocketFactory =
                (SSLSocketFactory)SSLSocketFactory.getDefault();
        }
        return defaultSSLSocketFactory;
    }

    public void setSSLSocketFactory(SSLSocketFactory sf) {
        if (sf == null) {
            throw new IllegalArgumentException(
                "no SSLSocketFactory specified");
        }

        SecurityManager sm = System.getSecurityManager();
        if (sm != null) {
            sm.checkSetFactory();
        }
        sslSocketFactory = sf;
    }

    public SSLSocketFactory getSSLSocketFactory() {
        return sslSocketFactory;
    }
}
