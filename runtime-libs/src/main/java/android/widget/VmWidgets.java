package android.widget;

/** Native default-style initialization for built-in widget hierarchies. */
public final class VmWidgets {
    private VmWidgets() {
    }

    public static native void initButton(Button button);
    public static native void initSwitch(Switch view);
    public static native void initEditText(EditText view);
    public static native void initProgressBar(ProgressBar view);
}
