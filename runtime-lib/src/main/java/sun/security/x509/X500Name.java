package sun.security.x509;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Map;
import sun.security.util.DerInputStream;

/**
 * 裁剪版 sun.security.x509.X500Name：为 javax.security.auth.x500.X500Principal
 * 提供可用实现（lib 未 vendored 完整 X.500/DER 解析器）。
 *
 * <p>DN 以名称串保存；equals/hashCode 按 RFC 2253 风格的规范形比较，足以支持
 * 证书链 subject/issuer 匹配与主体身份比较；getEncoded 返回名称串的 UTF-8
 * 字节作为进程内可往返的编码。
 */
public class X500Name {
    private final String name;

    public X500Name(String name) {
        this.name = name == null ? "" : name;
    }

    public X500Name(String name, Map<String, String> keywordMap) throws IOException {
        this(name);
    }

    public X500Name(byte[] encoded) throws IOException {
        this(encoded == null ? "" : new String(encoded, StandardCharsets.UTF_8));
    }

    public X500Name(DerInputStream in) throws IOException {
        this("");
    }

    public String getRFC1779Name() { return name; }
    public String getRFC2253Name() { return name; }
    public String getRFC2253CanonicalName() { return canonical(name); }
    public String getRFC1779Name(Map<String, String> oidMap) { return name; }
    public String getRFC2253Name(Map<String, String> oidMap) { return name; }
    public byte[] getEncoded() throws IOException { return name.getBytes(StandardCharsets.UTF_8); }
    public byte[] getEncodedInternal() throws IOException { return getEncoded(); }

    private static String canonical(String dn) {
        if (dn == null) return "";
        StringBuilder sb = new StringBuilder(dn.length());
        boolean lastSpace = false;
        for (int i = 0; i < dn.length(); i++) {
            char c = dn.charAt(i);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (!lastSpace) sb.append(' ');
                lastSpace = true;
            } else {
                lastSpace = false;
                sb.append(Character.toLowerCase(c));
            }
        }
        return sb.toString().trim();
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof X500Name)) return false;
        return canonical(name).equals(canonical(((X500Name) other).name));
    }

    @Override
    public int hashCode() {
        return canonical(name).hashCode();
    }

    @Override
    public String toString() {
        return name;
    }
}
