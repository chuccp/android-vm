package android.content;

/** A ContextWrapper whose base context may be replaced at runtime. */
public class MutableContextWrapper extends ContextWrapper {
    public MutableContextWrapper(Context base) {
        super(base);
    }

    public void setBaseContext(Context base) {
        attachBaseContext(base);
    }
}