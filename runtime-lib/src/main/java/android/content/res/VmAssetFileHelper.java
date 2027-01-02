package android.content.res;

import android.os.ParcelFileDescriptor;
import java.io.File;
import java.io.FileNotFoundException;

/** AOSP ContentResolver.openAssetFileDescriptor 的 guest 侧文件打开实现。 */
public final class VmAssetFileHelper {
    private VmAssetFileHelper() {}

    public static AssetFileDescriptor openFile(String path, String mode)
            throws FileNotFoundException {
        if (path == null) throw new FileNotFoundException("null path");
        File file = new File(path);
        int bits = ParcelFileDescriptor.parseMode(mode);
        ParcelFileDescriptor pfd = ParcelFileDescriptor.open(file, bits);
        long len = file.length();
        return new AssetFileDescriptor(pfd, 0, len, len);
    }

    public static ParcelFileDescriptor openFd(String path, String mode)
            throws FileNotFoundException {
        if (path == null) throw new FileNotFoundException("null path");
        return ParcelFileDescriptor.open(new File(path), ParcelFileDescriptor.parseMode(mode));
    }
}
