package android.content.res;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;
import android.os.ParcelFileDescriptor;

import java.io.Closeable;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Descriptor for an asset or resource sub-range.
 *
 * <p>This mirrors the public android.content.res.AssetFileDescriptor API used by
 * content resolvers and image/video loaders. The descriptor owns the underlying
 * ParcelFileDescriptor and exposes the start offset and declared length together
 * with that descriptor, exactly like the platform object.
 */
public class AssetFileDescriptor implements Parcelable, Closeable {
    public static final long UNKNOWN_LENGTH = -1;

    private final ParcelFileDescriptor mFd;
    private final long mStartOffset;
    private final long mLength;
    private final Bundle mExtras;

    public AssetFileDescriptor(ParcelFileDescriptor fd, long startOffset, long length) {
        this(fd, startOffset, length, null);
    }

    public AssetFileDescriptor(ParcelFileDescriptor fd, long startOffset, long length,
                               Bundle extras) {
        if (fd == null) {
            throw new IllegalArgumentException("fd must not be null");
        }
        if (length < UNKNOWN_LENGTH) {
            throw new IllegalArgumentException("length must be >= 0, or UNKNOWN_LENGTH");
        }
        mFd = fd;
        mStartOffset = startOffset;
        mLength = length;
        mExtras = extras;
    }

    public ParcelFileDescriptor getParcelFileDescriptor() {
        return mFd;
    }

    public long getStartOffset() {
        return mStartOffset;
    }

    public long getDeclaredLength() {
        return mLength;
    }

    public long getLength() {
        if (mLength >= 0) {
            return mLength;
        }
        long size = mFd.getStatSize();
        return size >= 0 ? Math.max(0, size - mStartOffset) : UNKNOWN_LENGTH;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    public InputStream createInputStream() throws IOException {
        FileInputStream stream = new FileInputStream(mFd.getFileDescriptor());
        if (mStartOffset != 0) {
            stream.getChannel().position(mStartOffset);
        }
        return stream;
    }

    public OutputStream createOutputStream() throws IOException {
        return createOutputStream(0);
    }

    public OutputStream createOutputStream(int mode) throws IOException {
        FileOutputStream stream = new FileOutputStream(mFd.getFileDescriptor());
        if (mStartOffset != 0) {
            stream.getChannel().position(mStartOffset);
        }
        return stream;
    }

    @Override
    public void close() throws IOException {
        mFd.close();
    }

    @Override
    public int describeContents() {
        return CONTENTS_FILE_DESCRIPTOR;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeParcelable(mFd, flags);
        dest.writeLong(mStartOffset);
        dest.writeLong(mLength);
        dest.writeBundle(mExtras);
    }

    @Override
    public String toString() {
        return "AssetFileDescriptor{"
                + mFd
                + ", startOffset=" + mStartOffset
                + ", length=" + mLength
                + ", extras=" + mExtras
                + "}";
    }

    public static final Parcelable.Creator<AssetFileDescriptor> CREATOR =
            new Parcelable.Creator<AssetFileDescriptor>() {
                @Override
                public AssetFileDescriptor createFromParcel(Parcel source) {
                    ParcelFileDescriptor fd =
                            source.readParcelable(ParcelFileDescriptor.class.getClassLoader());
                    long startOffset = source.readLong();
                    long length = source.readLong();
                    Bundle extras = source.readBundle();
                    return new AssetFileDescriptor(fd, startOffset, length, extras);
                }

                @Override
                public AssetFileDescriptor[] newArray(int size) {
                    return new AssetFileDescriptor[size];
                }
            };
}
