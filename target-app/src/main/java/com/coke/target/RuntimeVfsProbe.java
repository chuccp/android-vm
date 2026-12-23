package com.coke.target;

import android.content.Context;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;

final class RuntimeVfsProbe {
    private RuntimeVfsProbe() {}

    static void run(Context context) {
        RuntimeCompletionProbe.check("vfs.private_roundtrip", () -> {
            File file = new File(context.getFilesDir(), "completion-vfs-probe.txt");
            try (FileOutputStream output = new FileOutputStream(file)) {
                output.write(0x56);
                output.write(0x4d);
            }
            if (!file.isFile() || file.length() != 2) {
                throw new AssertionError("private file roundtrip");
            }
            file.delete();
        });
        RuntimeCompletionProbe.check("vfs.proc_self", () -> {
            File status = new File("/proc/self/status");
            if (!status.isFile()) throw new AssertionError("/proc/self/status missing");
            try (FileInputStream input = new FileInputStream(status)) {
                if (input.read() < 0) throw new AssertionError("empty status");
            }
        });
        RuntimeCompletionProbe.check("vfs.host_private_denied", () -> {
            if (new File("/data/data/com.nestvm.host").exists()) {
                throw new AssertionError("host private directory visible to Guest");
            }
        });
    }
}
