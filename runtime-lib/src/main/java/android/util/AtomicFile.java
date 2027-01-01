package android.util;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;

/**
 * Guest 侧 android.util.AtomicFile（AOSP 语义：临时文件写入 + rename 原子提交）。
 *
 * <p>默认文件布局：{@code base} 为正式文件，{@code base.new} 为写入中的新文件，
 * {@code base.bak} 为旧版本回退文件。读取优先正式文件，写入先落到新文件，
 * finishWrite 后替换正式文件；失败时清理新文件并保留旧版本。
 */
public class AtomicFile {
    private final File mBaseName;
    private final File mNewName;
    private final File mLegacyBackupName;

    public AtomicFile() {
        this(new File("atomic.tmp"));
    }

    public AtomicFile(File baseName) {
        mBaseName = baseName;
        mNewName = new File(baseName.getPath() + ".new");
        mLegacyBackupName = new File(baseName.getPath() + ".bak");
    }

    public AtomicFile(File baseName, File backupDirectory) {
        mBaseName = baseName;
        if (backupDirectory != null) {
            mNewName = new File(backupDirectory, baseName.getName() + ".new");
            mLegacyBackupName = new File(backupDirectory, baseName.getName() + ".bak");
        } else {
            mNewName = new File(baseName.getPath() + ".new");
            mLegacyBackupName = new File(baseName.getPath() + ".bak");
        }
    }

    public File getBaseFile() {
        return mBaseName;
    }

    public void delete() {
        mBaseName.delete();
        mNewName.delete();
        mLegacyBackupName.delete();
    }

    public FileOutputStream startWrite() {
        if (mLegacyBackupName.exists()) {
            mBaseName.delete();
            mLegacyBackupName.renameTo(mBaseName);
        }
        try {
            return new FileOutputStream(mNewName);
        } catch (FileNotFoundException e) {
            File parent = mNewName.getParentFile();
            if (parent != null && !parent.exists()) {
                parent.mkdirs();
            }
            try {
                return new FileOutputStream(mNewName);
            } catch (FileNotFoundException e2) {
                return null;
            }
        }
    }

    public void finishWrite(FileOutputStream stream) {
        if (stream == null) {
            return;
        }
        try {
            stream.flush();
        } catch (IOException ignored) {
        }
        try {
            stream.close();
        } catch (IOException ignored) {
        }
        if (!mNewName.exists()) {
            return;
        }
        if (mBaseName.exists()) {
            mLegacyBackupName.delete();
            if (!mBaseName.renameTo(mLegacyBackupName)) {
                mBaseName.delete();
            }
        }
        mNewName.renameTo(mBaseName);
        mLegacyBackupName.delete();
    }

    public void failWrite(FileOutputStream stream) {
        if (stream == null) {
            return;
        }
        try {
            stream.close();
        } catch (IOException ignored) {
        }
        mNewName.delete();
    }

    public FileInputStream openRead() throws FileNotFoundException {
        if (mLegacyBackupName.exists()) {
            mBaseName.delete();
            mLegacyBackupName.renameTo(mBaseName);
        }
        return new FileInputStream(mBaseName);
    }

    public long getLastModifiedTime() {
        if (mLegacyBackupName.exists()) {
            return mLegacyBackupName.lastModified();
        }
        if (mNewName.exists()) {
            return mNewName.lastModified();
        }
        return mBaseName.lastModified();
    }

    public byte[] readFully() throws IOException {
        FileInputStream stream = openRead();
        try {
            int avail = stream.available();
            byte[] data = new byte[avail >= 0 ? avail : 0];
            int pos = 0;
            while (true) {
                if (pos >= data.length) {
                    int next = stream.read();
                    if (next < 0) {
                        return data;
                    }
                    byte[] grown = new byte[data.length == 0 ? 64 : data.length * 2];
                    System.arraycopy(data, 0, grown, 0, pos);
                    data = grown;
                    data[pos++] = (byte) next;
                } else {
                    int n = stream.read(data, pos, data.length - pos);
                    if (n < 0) {
                        if (pos == data.length) {
                            return data;
                        }
                        byte[] exact = new byte[pos];
                        System.arraycopy(data, 0, exact, 0, pos);
                        return exact;
                    }
                    pos += n;
                }
            }
        } finally {
            try {
                stream.close();
            } catch (IOException ignored) {
            }
        }
    }

    @Override
    public String toString() {
        return mBaseName.toString();
    }
}
