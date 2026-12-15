package java.nio.channels;

import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;

/** Guest-process file-lock table; host path locking stays behind the file seam. */
final class FileLockImpl extends FileLock {
    private static final HashMap<String, ArrayList<FileLockImpl>> LOCKS =
            new HashMap<>();

    private final String path;
    private boolean valid = true;

    private FileLockImpl(FileChannel channel, String path,
                         long position, long size, boolean shared) {
        super(channel, position, size, shared);
        this.path = path;
    }

    static FileLock acquire(FileChannel channel, String path,
                            long position, long size, boolean shared)
            throws IOException {
        if (path == null) throw new IOException("Channel has no file");
        synchronized (LOCKS) {
            ArrayList<FileLockImpl> held = LOCKS.get(path);
            if (held == null) {
                held = new ArrayList<>();
                LOCKS.put(path, held);
            }
            for (int index = held.size() - 1; index >= 0; index--) {
                FileLockImpl lock = held.get(index);
                if (!lock.isValid()) {
                    held.remove(index);
                } else if (lock.overlaps(position, size)) {
                    throw new OverlappingFileLockException();
                }
            }
            FileLockImpl lock =
                    new FileLockImpl(channel, path, position, size, shared);
            held.add(lock);
            return lock;
        }
    }

    static void releaseAll(FileChannel channel) {
        synchronized (LOCKS) {
            ArrayList<String> empty = new ArrayList<>();
            for (HashMap.Entry<String, ArrayList<FileLockImpl>> entry
                    : LOCKS.entrySet()) {
                ArrayList<FileLockImpl> held = entry.getValue();
                for (int index = held.size() - 1; index >= 0; index--) {
                    if (held.get(index).channel() == channel) {
                        held.get(index).valid = false;
                        held.remove(index);
                    }
                }
                if (held.isEmpty()) empty.add(entry.getKey());
            }
            for (int index = 0; index < empty.size(); index++) {
                LOCKS.remove(empty.get(index));
            }
        }
    }

    @Override
    public boolean isValid() {
        FileChannel channel = channel();
        return valid && channel != null && channel.isOpen();
    }

    @Override
    public void release() throws IOException {
        synchronized (LOCKS) {
            if (!valid) return;
            valid = false;
            ArrayList<FileLockImpl> held = LOCKS.get(path);
            if (held == null) return;
            held.remove(this);
            if (held.isEmpty()) LOCKS.remove(path);
        }
    }
}
