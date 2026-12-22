package android.util;

import java.io.ByteArrayOutputStream;
import java.io.FilterInputStream;
import java.io.IOException;
import java.io.InputStream;

/**
 * Guest 侧 android.util.Base64InputStream（AOSP 公开面补齐）。
 *
 * <p>按 AOSP 语义：从底层流读取 Base64 文本，按 flags 解码后以字节流形式返回。
 */
public class Base64InputStream extends FilterInputStream {
    private final int flags;
    private byte[] decoded;
    private int pos;
    private boolean closed;

    public Base64InputStream(InputStream in, int flags) {
        super(in);
        this.flags = flags;
    }

    private void ensureDecoded() throws IOException {
        if (decoded != null) return;
        InputStream in = this.in;
        if (in == null) {
            decoded = new byte[0];
            return;
        }
        ByteArrayOutputStream raw = new ByteArrayOutputStream();
        byte[] buf = new byte[4096];
        int n;
        while ((n = in.read(buf)) != -1) {
            if (n > 0) raw.write(buf, 0, n);
        }
        byte[] input = raw.toByteArray();
        decoded = Base64.decode(input, flags);
        pos = 0;
    }

    @Override
    public boolean markSupported() {
        return false;
    }

    @Override
    public void mark(int readlimit) {
    }

    @Override
    public void reset() throws IOException {
        throw new IOException("mark/reset not supported");
    }

    @Override
    public int available() throws IOException {
        ensureDecoded();
        int rem = decoded.length - pos;
        return rem < 0 ? 0 : rem;
    }

    @Override
    public long skip(long n) throws IOException {
        ensureDecoded();
        if (n <= 0) return 0;
        int rem = decoded.length - pos;
        int skip = (int) Math.min(n, rem);
        pos += skip;
        return skip;
    }

    @Override
    public int read() throws IOException {
        ensureDecoded();
        if (pos >= decoded.length) return -1;
        return decoded[pos++] & 0xff;
    }

    @Override
    public int read(byte[] b, int off, int len) throws IOException {
        if (b == null) throw new NullPointerException();
        if (off < 0 || len < 0 || off + len > b.length) throw new IndexOutOfBoundsException();
        if (len == 0) return 0;
        ensureDecoded();
        if (pos >= decoded.length) return -1;
        int n = Math.min(len, decoded.length - pos);
        System.arraycopy(decoded, pos, b, off, n);
        pos += n;
        return n;
    }

    @Override
    public void close() throws IOException {
        if (closed) return;
        closed = true;
        if (in != null) in.close();
    }
}
