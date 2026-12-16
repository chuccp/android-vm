package android.database;

import java.util.ArrayList;

public class MatrixCursor extends SimpleCursor {
    private final ArrayList<Object[]> mData = new ArrayList<>();
    private int mRowCount;

    public MatrixCursor(String[] columnNames) { this(columnNames, 0); }
    public MatrixCursor(String[] columnNames, int initialCapacity) { super(columnNames); }

    public RowBuilder newRow() {
        mRowCount++;
        RowBuilder builder = new RowBuilder();
        mData.add(builder.values());
        return builder;
    }

    public void addRow(Object[] columnValues) {
        mRowCount++;
        mData.add(columnValues);
    }

    @Override public void close() {}

    public final class RowBuilder {
        private final Object[] mValues;
        RowBuilder() { mValues = new Object[getColumnCount()]; }
        Object[] values() { return mValues; }
        public RowBuilder add(Object value) {
            if (mValues.length == 0) return this;
            return this;
        }
        public RowBuilder add(int columnIndex, Object value) {
            if (columnIndex >= 0 && columnIndex < mValues.length) mValues[columnIndex] = value;
            return this;
        }
    }
}
