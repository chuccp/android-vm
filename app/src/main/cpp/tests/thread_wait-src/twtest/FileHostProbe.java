package twtest;

import java.io.File;

/** Verifies java.io.File public logic over the VmFileHost narrow seam. */
public final class FileHostProbe {
    private static String check(boolean condition, String name) {
        return name + (condition ? ": OK\n" : ": FAIL\n");
    }

    public static String run() {
        StringBuilder out = new StringBuilder();
        File runtime = new File(
                "/data/local/tmp/dexvm-thread-hostless/runtime-lib-debug.apk");
        out.append(check(runtime.isFile(), "file-host-is-file"));
        out.append(check(runtime.exists(), "file-host-exists"));
        out.append(check(runtime.length() > 0L, "file-host-length"));
        out.append(check("runtime-lib-debug.apk".equals(runtime.getName()),
                "file-host-name"));
        out.append(check(runtime.getAbsolutePath().equals(runtime.getPath()),
                "file-host-path"));

        File parent = runtime.getParentFile();
        String[] names = parent == null ? null : parent.list();
        boolean listed = false;
        if (names != null) {
            for (String name : names) {
                if ("runtime-lib-debug.apk".equals(name)) {
                    listed = true;
                    break;
                }
            }
        }
        out.append(check(listed, "file-host-list"));
        return out.toString();
    }
}
