package android.database;

public class MergeCursor extends CursorWrapper {
    private final Cursor[] mCursors;
    public MergeCursor(Cursor[] cursors) {
        super(cursors != null && cursors.length > 0 ? cursors[0] : new SimpleCursor());
        mCursors = cursors == null ? new Cursor[0] : cursors;
    }
    @Override public Cursor getWrappedCursor() { return mCursors.length > 0 ? mCursors[0] : null; }
}
