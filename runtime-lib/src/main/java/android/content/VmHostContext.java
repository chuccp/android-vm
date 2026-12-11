package android.content;

import android.content.res.Resources;

/** Host seam for Context capabilities that do not belong in guest state. */
public final class VmHostContext {
    private static final Resources RESOURCES = new Resources();
    private static final String DATA_ROOT =
            "/data/user/0/com.dexvm.host/files/apps";

    private VmHostContext() {
    }

    public static Resources getResources(Context context) {
        Resources resources =
                android.content.res.VmHostResources.getAppResources(context);
        return resources == null ? RESOURCES : resources;
    }

    public static java.io.File dataDir(Context context) {
        String packageName = context.getPackageName();
        if (packageName == null || packageName.isEmpty()) {
            String className = context.getClass().getName();
            int dot = className.lastIndexOf('.');
            packageName = dot > 0 ? className.substring(0, dot) : "app";
        }
        return new java.io.File(DATA_ROOT, packageName);
    }

    public static java.io.File subdir(Context context, String name) {
        java.io.File dir = new java.io.File(dataDir(context), name);
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }
}
