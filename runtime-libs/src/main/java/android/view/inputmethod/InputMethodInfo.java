package android.view.inputmethod;

/** Installed input method metadata. */
public final class InputMethodInfo {
    private final String id;
    private final String packageName;
    private final String serviceName;

    public InputMethodInfo(String id, String packageName, String serviceName) {
        this.id = id;
        this.packageName = packageName;
        this.serviceName = serviceName;
    }

    public String getId() {
        return id;
    }

    public String getPackageName() {
        return packageName;
    }

    public String getServiceName() {
        return serviceName;
    }
}
