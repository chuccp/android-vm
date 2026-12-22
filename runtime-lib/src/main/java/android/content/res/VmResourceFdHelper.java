package android.content.res;

import android.os.ParcelFileDescriptor;
import java.io.IOException;

/** Resources.openRawResourceFd 的 guest 侧装配实现（AOSP fd + offset + length 语义）。 */
public final class VmResourceFdHelper {
    private VmResourceFdHelper() {}

    public static AssetFileDescriptor open(Resources res, int id)
            throws Resources.NotFoundException {
        long[] info = VmResources.openRawFd(res, id);
        if (info == null || info.length < 3) {
            throw new Resources.NotFoundException(
                    "Resource ID #0x" + Integer.toHexString(id));
        }
        try {
            ParcelFileDescriptor pfd = ParcelFileDescriptor.fromFd((int) info[0]);
            return new AssetFileDescriptor(pfd, info[1], info[2]);
        } catch (IOException e) {
            Resources.NotFoundException nf = new Resources.NotFoundException(
                    "Resource ID #0x" + Integer.toHexString(id));
            nf.initCause(e);
            throw nf;
        }
    }
}
