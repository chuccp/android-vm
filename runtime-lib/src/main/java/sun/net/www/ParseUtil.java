package sun.net.www;

import java.io.UnsupportedEncodingException;
import java.net.URI;
import java.nio.charset.StandardCharsets;

/** Android 上缺失的 sun.net.www.ParseUtil（URL/Socket 路径编码辅助）。 */
public class ParseUtil {
    private static final char[] hexDigits = {
        '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'
    };

    private static int hexValue(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    public static String decode(String s) {
        if (s == null || s.indexOf('%') < 0) return s;
        int n = s.length();
        StringBuilder sb = new StringBuilder(n);
        byte[] buf = new byte[n];
        int i = 0;
        while (i < n) {
            char c = s.charAt(i);
            if (c == '%' && i + 2 < n) {
                int hi = hexValue(s.charAt(i + 1));
                int lo = hexValue(s.charAt(i + 2));
                if (hi >= 0 && lo >= 0) {
                    int blen = 0;
                    while (i + 2 < n && s.charAt(i) == '%') {
                        int h = hexValue(s.charAt(i + 1));
                        int l = hexValue(s.charAt(i + 2));
                        if (h < 0 || l < 0) break;
                        buf[blen++] = (byte) ((h << 4) | l);
                        i += 3;
                    }
                    sb.append(new String(buf, 0, blen, StandardCharsets.UTF_8));
                    continue;
                }
                sb.append(c).append(s.charAt(i + 1)).append(s.charAt(i + 2));
                i += 3;
                continue;
            }
            sb.append(c);
            i++;
        }
        return sb.toString();
    }

    private static boolean isPathSafe(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9') || "-_.!~*'()".indexOf(c) >= 0
            || c == '/' || c == ':' || c == '@' || c == '&' || c == '='
            || c == '+' || c == '$' || c == ',' || c == ';' || c == '?';
    }

    public static String encodePath(String path) {
        if (path == null || path.isEmpty()) return path;
        boolean need = false;
        for (int i = 0; i < path.length(); i++) {
            if (!isPathSafe(path.charAt(i))) { need = true; break; }
        }
        if (!need) return path;
        StringBuilder sb = new StringBuilder(path.length());
        for (int i = 0; i < path.length(); i++) {
            char c = path.charAt(i);
            if (isPathSafe(c)) {
                sb.append(c);
            } else if (c == ' ') {
                sb.append("%20");
            } else if (c == '%') {
                sb.append("%25");
            } else {
                byte[] bytes = String.valueOf(c).getBytes(StandardCharsets.UTF_8);
                for (byte b : bytes) {
                    sb.append('%').append(hexDigits[(b >> 4) & 0xF]).append(hexDigits[b & 0xF]);
                }
            }
        }
        return sb.toString();
    }

    public static URI toURI(String s) throws UnsupportedEncodingException {
        try {
            return new URI(encodePath(s));
        } catch (Exception e) {
            throw new IllegalArgumentException(e);
        }
    }

    public static String toURIPath(String s) {
        return encodePath(s);
    }
}
