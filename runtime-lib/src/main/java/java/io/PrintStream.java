package java.io;

import java.nio.charset.Charset;
import java.nio.charset.IllegalCharsetNameException;
import java.nio.charset.UnsupportedCharsetException;
import java.util.Locale;
import java.util.Objects;

// AOSP 语义：PrintStream 把所有 IOException 吞成「错误标志」而不外抛，
// 因此 print/println/printf 永不抛 IO 异常，调用方只能靠 checkError() 得知失败。
// PrintWriter 依赖本类（instanceof + psOut 字段），java.io 缺它会让
// System.out 整条链路在虚派发上抛 NoSuchMethodError。
public class PrintStream extends FilterOutputStream implements Appendable {

    private final boolean autoFlush;
    private boolean trouble = false;

    private static Charset toCharset(String csn)
            throws UnsupportedEncodingException {
        Objects.requireNonNull(csn, "charsetName");
        try {
            return Charset.forName(csn);
        } catch (IllegalCharsetNameException | UnsupportedCharsetException unused) {
            throw new UnsupportedEncodingException(csn);
        }
    }

    public PrintStream(OutputStream out) {
        this(out, false);
    }

    public PrintStream(OutputStream out, boolean autoFlush) {
        this(out, autoFlush, Charset.defaultCharset());
    }

    public PrintStream(OutputStream out, boolean autoFlush, String encoding)
            throws UnsupportedEncodingException {
        this(out, autoFlush, toCharset(encoding));
    }

    public PrintStream(OutputStream out, boolean autoFlush, Charset charset) {
        super(Objects.requireNonNull(out, "out"));
        this.autoFlush = autoFlush;
    }

    public PrintStream(String fileName) throws FileNotFoundException {
        this(new BufferedOutputStream(new FileOutputStream(fileName)), false);
    }

    public PrintStream(String fileName, String csn)
            throws FileNotFoundException, UnsupportedEncodingException {
        this(new BufferedOutputStream(new FileOutputStream(fileName)), false, csn);
    }

    public PrintStream(File file) throws FileNotFoundException {
        this(new BufferedOutputStream(new FileOutputStream(file)), false);
    }

    public PrintStream(File file, String csn)
            throws FileNotFoundException, UnsupportedEncodingException {
        this(new BufferedOutputStream(new FileOutputStream(file)), false, csn);
    }

    private void ensureOpen() throws IOException {
        if (out == null) throw new IOException("Stream closed");
    }

    // ---- 输出面：吞 IOException，只置错误位 ----

    @Override
    public void write(int value) {
        try {
            synchronized (this) {
                ensureOpen();
                out.write(value);
                if (autoFlush && value == '\n') out.flush();
            }
        } catch (InterruptedIOException unused) {
            Thread.currentThread().interrupt();
            trouble = true;
        } catch (IOException unused) {
            trouble = true;
        }
    }

    @Override
    public void write(byte[] source, int offset, int length) {
        try {
            synchronized (this) {
                ensureOpen();
                out.write(source, offset, length);
                if (autoFlush) out.flush();
            }
        } catch (InterruptedIOException unused) {
            Thread.currentThread().interrupt();
            trouble = true;
        } catch (IOException unused) {
            trouble = true;
        }
    }

    @Override
    public void flush() {
        try {
            synchronized (this) {
                ensureOpen();
                out.flush();
            }
        } catch (IOException unused) {
            trouble = true;
        }
    }

    @Override
    public void close() {
        try {
            synchronized (this) {
                if (out == null) return;
                out.flush();
                out.close();
                out = null;
            }
        } catch (IOException unused) {
            trouble = true;
        }
    }

    public boolean checkError() {
        if (out != null) flush();
        return trouble;
    }

    protected void setError() {
        trouble = true;
    }

    protected void clearError() {
        trouble = false;
    }

    // ---- print / println ----

    private void writeText(String text) {
        if (text == null) text = "null";
        try {
            synchronized (this) {
                ensureOpen();
                out.write(text.getBytes());
                if (autoFlush) out.flush();
            }
        } catch (InterruptedIOException unused) {
            Thread.currentThread().interrupt();
            trouble = true;
        } catch (IOException unused) {
            trouble = true;
        }
    }

    public void print(boolean value) { writeText(String.valueOf(value)); }

    public void print(char value) { writeText(String.valueOf(value)); }

    public void print(int value) { writeText(String.valueOf(value)); }

    public void print(long value) { writeText(String.valueOf(value)); }

    public void print(float value) { writeText(String.valueOf(value)); }

    public void print(double value) { writeText(String.valueOf(value)); }

    public void print(char[] value) { writeText(new String(value)); }

    public void print(String value) { writeText(value); }

    public void print(Object value) { writeText(String.valueOf(value)); }

    public void println() { writeText("\n"); }

    public void println(boolean value) { writeText(String.valueOf(value) + "\n"); }

    public void println(char value) { writeText(String.valueOf(value) + "\n"); }

    public void println(int value) { writeText(String.valueOf(value) + "\n"); }

    public void println(long value) { writeText(String.valueOf(value) + "\n"); }

    public void println(float value) { writeText(String.valueOf(value) + "\n"); }

    public void println(double value) { writeText(String.valueOf(value) + "\n"); }

    public void println(char[] value) { writeText(new String(value) + "\n"); }

    public void println(String value) { writeText(value + "\n"); }

    public void println(Object value) { writeText(String.valueOf(value) + "\n"); }

    // ---- format / printf ----

    public PrintStream format(String format, Object... args) {
        return format(Locale.getDefault(), format, args);
    }

    public PrintStream format(Locale locale, String format, Object... args) {
        Objects.requireNonNull(format, "format");
        writeText(String.format(locale, format, args));
        return this;
    }

    public PrintStream printf(String format, Object... args) {
        return format(format, args);
    }

    public PrintStream printf(Locale locale, String format, Object... args) {
        return format(locale, format, args);
    }

    // ---- Appendable ----

    @Override
    public PrintStream append(CharSequence value) {
        writeText(String.valueOf(value));
        return this;
    }

    @Override
    public PrintStream append(CharSequence value, int start, int end) {
        writeText(value == null ? "null" : value.subSequence(start, end).toString());
        return this;
    }

    @Override
    public PrintStream append(char value) {
        writeText(String.valueOf(value));
        return this;
    }
}
