package android.database;

public abstract class AbstractWindowedCursor extends SimpleCursor {
    private CursorWindow mWindow;
    protected AbstractWindowedCursor() { super(new String[0]); }
    protected AbstractWindowedCursor(String[] columns) { super(columns); }
    public CursorWindow getWindow() { return mWindow; }
    public boolean hasWindow() { return mWindow != null; }
    public void setWindow(CursorWindow window) { mWindow = window; }
    public void fillWindow(int position, CursorWindow window) {}
    public boolean onMove(int oldPosition, int newPosition) { return true; }
}
