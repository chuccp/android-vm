package android.content.res;

import android.os.ParcelFileDescriptor;

import java.io.Closeable;
import java.io.FileDescriptor;
import java.io.IOException;

/**
 * Minimal AOSP android.content.res.AssetFileDescriptor. Glide registers asset
 * loaders during registry initialization, which requires this descriptor type
 * to exist even when the requested image is remote.
 */
public class AssetFileDescriptor implements Closeable {

    private final ParcelFileDescriptor mParcelFileDescriptor;
    private final long mStartOffset;
    private final long mLength;
    private final long mDeclaredLength;

    public AssetFileDescriptor(ParcelFileDescriptor fd, long startOffset, long length) {
        this(fd, startOffset, length, length);
    }

    public AssetFileDescriptor(ParcelFileDescriptor fd, long startOffset, long length,
            long declaredLength) {
        mParcelFileDescriptor = fd;
        mStartOffset = startOffset;
        mLength = length;
        mDeclaredLength = declaredLength;
    }

    public FileDescriptor getFileDescriptor() {
        return mParcelFileDescriptor != null ? mParcelFileDescriptor.getFileDescriptor() : null;
    }

    public ParcelFileDescriptor getParcelFileDescriptor() {
        return mParcelFileDescriptor;
    }

    public long getStartOffset() {
        return mStartOffset;
    }

    public long getLength() {
        return mLength;
    }

    public long getDeclaredLength() {
        return mDeclaredLength;
    }

    public java.io.FileInputStream createInputStream() throws IOException {
        java.io.FileDescriptor fd = getFileDescriptor();
        if (fd == null) throw new IOException("AssetFileDescriptor has no fd");
        java.io.FileInputStream in = new java.io.FileInputStream(fd);
        long skip = mStartOffset;
        while (skip > 0) {
            long n = in.skip(skip);
            if (n <= 0) break;
            skip -= n;
        }
        return new AutoCloseInputStream(in, this, mLength);
    }

    private static final class AutoCloseInputStream extends java.io.FileInputStream {
        private final AssetFileDescriptor owner;
        private long remaining;
        private boolean closed;

        AutoCloseInputStream(java.io.FileInputStream in, AssetFileDescriptor owner, long length) throws IOException {
            super(in.getFD());
            this.owner = owner;
            this.remaining = length;
        }

        @Override
        public int read() throws IOException {
            if (remaining == 0) return -1;
            int b = super.read();
            if (b >= 0 && remaining > 0) remaining--;
            return b;
        }

        @Override
        public int read(byte[] b) throws IOException {
            return read(b, 0, b.length);
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            if (remaining == 0) return -1;
            if (remaining > 0 && len > remaining) len = (int) remaining;
            int n = super.read(b, off, len);
            if (n > 0 && remaining > 0) remaining -= n;
            return n;
        }

        @Override
        public long skip(long n) throws IOException {
            if (remaining == 0) return 0;
            if (remaining > 0 && n > remaining) n = remaining;
            long skipped = super.skip(n);
            if (skipped > 0 && remaining > 0) remaining -= skipped;
            return skipped;
        }

        @Override
        public void close() throws IOException {
            if (closed) return;
            closed = true;
            try {
                super.close();
            } finally {
                owner.close();
            }
        }
    }

    @Override
    public void close() throws IOException {
        if (mParcelFileDescriptor != null) mParcelFileDescriptor.close();
    }
}
