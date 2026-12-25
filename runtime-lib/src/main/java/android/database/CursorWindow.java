package android.database;

/** Minimal CursorWindow surface used by runtime-lib windowed cursors. */
public class CursorWindow {
    public static final int FIELD_TYPE_NULL = 0;
    public static final ParcelableCreator CREATOR = null;
    public interface ParcelableCreator {}

    private int mStartPosition;
    private int mNumRows;
    private int mNumColumns;

    public CursorWindow(String name) {}
    public CursorWindow(String name, long windowSizeBytes) {}
    public CursorWindow(boolean localWindow) {}

    public void acquireReference() {}
    public int getStartPosition() { return mStartPosition; }
    public void setStartPosition(int position) { mStartPosition = position; }
    public int getNumRows() { return mNumRows; }
    public boolean setNumColumns(int columnNum) { mNumColumns = columnNum; return true; }
    public boolean allocRow() { return true; }
    public void freeLastRow() {}
    public void close() {}
    public void clear() { mStartPosition = 0; mNumRows = 0; mNumColumns = 0; }
    public int getType(int row, int column) { return FIELD_TYPE_NULL; }
    public boolean putNull(int row, int column) { return true; }
    public boolean putLong(long value, int row, int column) { return true; }
    public boolean putDouble(double value, int row, int column) { return true; }
    public boolean putBlob(byte[] value, int row, int column) { return true; }
    public boolean putString(String value, int row, int column) { return true; }
    public byte[] getBlob(int row, int column) { return null; }
    public String getString(int row, int column) { return null; }
    public void copyStringToBuffer(int row, int column, CharArrayBuffer buffer) {}
    public long getLong(int row, int column) { return 0L; }
    public double getDouble(int row, int column) { return 0.0; }
    public int getInt(int row, int column) { return 0; }
    public float getFloat(int row, int column) { return 0.0f; }
    public short getShort(int row, int column) { return 0; }
}
