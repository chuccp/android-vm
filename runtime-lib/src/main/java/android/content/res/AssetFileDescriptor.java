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

    @Override
    public void close() throws IOException {
        if (mParcelFileDescriptor != null) mParcelFileDescriptor.close();
    }
}
