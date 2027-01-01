package java.nio.channels;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.Reader;
import java.io.Writer;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.nio.ByteBuffer;
import java.nio.charset.Charset;
import java.nio.charset.CharsetDecoder;
import java.nio.charset.CharsetEncoder;

/** java.nio.channels.Channels 的最小可用实现。 */
public final class Channels {
    private Channels() {}

    public static InputStream newInputStream(final ReadableByteChannel ch) {
        if (ch == null) throw new NullPointerException("ch");
        return new InputStream() {
            private boolean closed;
            private byte[] one;

            @Override
            public int read() throws IOException {
                if (closed) throw new IOException("Stream closed");
                if (one == null) one = new byte[1];
                ByteBuffer dst = ByteBuffer.wrap(one, 0, 1);
                int n = ch.read(dst);
                return n < 0 ? -1 : (one[0] & 0xff);
            }

            @Override
            public int read(byte[] b, int off, int len) throws IOException {
                if (closed) throw new IOException("Stream closed");
                if (b == null) throw new NullPointerException();
                if (off < 0 || len < 0 || off + len > b.length) {
                    throw new IndexOutOfBoundsException();
                }
                if (len == 0) return 0;
                ByteBuffer dst = ByteBuffer.wrap(b, off, len);
                return ch.read(dst);
            }

            @Override
            public void close() throws IOException {
                if (!closed) {
                    closed = true;
                    ch.close();
                }
            }
        };
    }

    public static OutputStream newOutputStream(final WritableByteChannel ch) {
        if (ch == null) throw new NullPointerException("ch");
        return new OutputStream() {
            private boolean closed;
            private byte[] one;

            @Override
            public void write(int b) throws IOException {
                if (closed) throw new IOException("Stream closed");
                if (one == null) one = new byte[1];
                one[0] = (byte) b;
                write(one, 0, 1);
            }

            @Override
            public void write(byte[] b, int off, int len) throws IOException {
                if (closed) throw new IOException("Stream closed");
                if (b == null) throw new NullPointerException();
                if (off < 0 || len < 0 || off + len > b.length) {
                    throw new IndexOutOfBoundsException();
                }
                int done = 0;
                while (done < len) {
                    int n = ch.write(ByteBuffer.wrap(b, off + done, len - done));
                    if (n <= 0) break;
                    done += n;
                }
            }

            @Override
            public void close() throws IOException {
                if (!closed) {
                    closed = true;
                    ch.close();
                }
            }
        };
    }

    public static Reader newReader(ReadableByteChannel ch, CharsetDecoder dec,
            int minBufferCap) {
        return new InputStreamReader(newInputStream(ch), dec);
    }

    public static Reader newReader(ReadableByteChannel ch, String csName)
            throws IOException {
        return new InputStreamReader(newInputStream(ch),
                Charset.forName(csName).newDecoder());
    }

    public static Reader newReader(ReadableByteChannel ch, Charset cs) {
        return new InputStreamReader(newInputStream(ch), cs.newDecoder());
    }

    public static Writer newWriter(WritableByteChannel ch, CharsetEncoder enc,
            int minBufferCap) {
        return new OutputStreamWriter(newOutputStream(ch), enc);
    }

    public static Writer newWriter(WritableByteChannel ch, String csName)
            throws IOException {
        return new OutputStreamWriter(newOutputStream(ch),
                Charset.forName(csName).newEncoder());
    }

    public static Writer newWriter(WritableByteChannel ch, Charset cs) {
        return new OutputStreamWriter(newOutputStream(ch), cs.newEncoder());
    }

    public static ReadableByteChannel newChannel(final InputStream in) {
        if (in == null) throw new NullPointerException("in");
        return new ReadableByteChannel() {
            private boolean open = true;

            @Override
            public int read(ByteBuffer dst) throws IOException {
                if (!open) throw new ClosedChannelException();
                if (dst == null) throw new NullPointerException();
                int pos = dst.position();
                int len = dst.remaining();
                if (len == 0) return 0;
                byte[] buf = new byte[len];
                int n = in.read(buf, 0, len);
                if (n > 0) {
                    dst.put(buf, 0, n);
                    dst.position(pos + n);
                }
                return n;
            }

            @Override
            public boolean isOpen() {
                return open;
            }

            @Override
            public void close() throws IOException {
                if (open) {
                    open = false;
                    in.close();
                }
            }
        };
    }

    public static WritableByteChannel newChannel(final OutputStream out) {
        if (out == null) throw new NullPointerException("out");
        return new WritableByteChannel() {
            private boolean open = true;

            @Override
            public int write(ByteBuffer src) throws IOException {
                if (!open) throw new ClosedChannelException();
                if (src == null) throw new NullPointerException();
                int len = src.remaining();
                if (len == 0) return 0;
                byte[] buf = new byte[len];
                int pos = src.position();
                src.get(buf, 0, len);
                out.write(buf, 0, len);
                src.position(pos + len);
                return len;
            }

            @Override
            public boolean isOpen() {
                return open;
            }

            @Override
            public void close() throws IOException {
                if (open) {
                    open = false;
                    out.close();
                }
            }
        };
    }
}
