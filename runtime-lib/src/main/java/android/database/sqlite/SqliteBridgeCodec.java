package android.database.sqlite;

import android.content.ContentValues;

import java.io.ByteArrayOutputStream;
import java.util.Map;

/**
 * Little-endian wire codec shared by the guest SQLiteDatabase facade and the
 * host SqliteBridge. Value tags mirror Cursor.FIELD_TYPE_*.
 */
final class SqliteBridgeCodec {
    static final int OP_OPEN = 1;
    static final int OP_CLOSE = 2;
    static final int OP_EXEC_SQL = 3;
    static final int OP_INSERT = 4;
    static final int OP_UPDATE = 5;
    static final int OP_DELETE = 6;
    static final int OP_QUERY = 7;
    static final int OP_STATEMENT_EXEC = 8;
    static final int OP_STATEMENT_INSERT = 9;
    static final int OP_STATEMENT_UPDATE_DELETE = 10;
    static final int OP_STATEMENT_QUERY_LONG = 11;
    static final int OP_STATEMENT_QUERY_STRING = 12;
    static final int OP_BEGIN = 13;
    static final int OP_END_TRANSACTION = 14;
    static final int OP_GET_VERSION = 15;
    static final int OP_SET_VERSION = 16;
    static final int OP_SET_WAL = 17;
    static final int OP_SET_FOREIGN_KEYS = 18;
    static final int OP_DELETE_DATABASE = 19;
    static final int OP_INTEGRITY_OK = 20;
    static final int OP_YIELD = 21;
    static final int OP_GET_MAXIMUM_SIZE = 22;
    static final int OP_SET_MAXIMUM_SIZE = 23;
    static final int OP_GET_PAGE_SIZE = 24;
    static final int OP_SET_PAGE_SIZE = 25;

    static final int VAL_NULL = 0;
    static final int VAL_INTEGER = 1;
    static final int VAL_FLOAT = 2;
    static final int VAL_STRING = 3;
    static final int VAL_BLOB = 4;

    private SqliteBridgeCodec() {
    }

    static final class Writer {
        private final ByteArrayOutputStream out = new ByteArrayOutputStream(64);

        void u8(int v) {
            out.write(v & 0xff);
        }

        void i32(int v) {
            out.write(v & 0xff);
            out.write((v >>> 8) & 0xff);
            out.write((v >>> 16) & 0xff);
            out.write((v >>> 24) & 0xff);
        }

        void i64(long v) {
            for (int i = 0; i < 8; i++) {
                out.write((int) ((v >>> (i * 8)) & 0xff));
            }
        }

        void f64(double v) {
            i64(Double.doubleToLongBits(v));
        }

        void utf8(String s) {
            if (s == null) {
                i32(-1);
                return;
            }
            byte[] bytes;
            try {
                bytes = s.getBytes("UTF-8");
            } catch (java.io.UnsupportedEncodingException e) {
                bytes = s.getBytes();
            }
            i32(bytes.length);
            out.write(bytes, 0, bytes.length);
        }

        void blob(byte[] bytes) {
            if (bytes == null) {
                i32(-1);
                return;
            }
            i32(bytes.length);
            out.write(bytes, 0, bytes.length);
        }

        void value(Object value) {
            if (value == null) {
                u8(VAL_NULL);
            } else if (value instanceof Long || value instanceof Integer
                    || value instanceof Short || value instanceof Byte) {
                u8(VAL_INTEGER);
                i64(((Number) value).longValue());
            } else if (value instanceof Double || value instanceof Float) {
                u8(VAL_FLOAT);
                f64(((Number) value).doubleValue());
            } else if (value instanceof byte[]) {
                u8(VAL_BLOB);
                blob((byte[]) value);
            } else {
                u8(VAL_STRING);
                utf8(String.valueOf(value));
            }
        }

        void values(Object[] args) {
            if (args == null) {
                i32(-1);
                return;
            }
            i32(args.length);
            for (Object arg : args) value(arg);
        }

        void contentValues(ContentValues values) {
            if (values == null) {
                i32(-1);
                return;
            }
            int count = values.size();
            i32(count);
            for (Map.Entry<String, Object> entry : values.valueSet()) {
                utf8(entry.getKey());
                value(entry.getValue());
            }
        }

        byte[] toByteArray() {
            return out.toByteArray();
        }
    }

    static final class Reader {
        private final byte[] data;
        private int pos;

        Reader(byte[] data) {
            this.data = data == null ? new byte[0] : data;
        }

        private void need(int n) {
            if (n < 0 || pos + n > data.length) {
                throw new SQLiteException("truncated SQLite bridge response");
            }
        }

        int u8() {
            need(1);
            return data[pos++] & 0xff;
        }

        int i32() {
            need(4);
            int v = (data[pos] & 0xff)
                    | ((data[pos + 1] & 0xff) << 8)
                    | ((data[pos + 2] & 0xff) << 16)
                    | ((data[pos + 3] & 0xff) << 24);
            pos += 4;
            return v;
        }

        long i64() {
            need(8);
            long v = 0;
            for (int i = 0; i < 8; i++) {
                v |= (long) (data[pos + i] & 0xff) << (i * 8);
            }
            pos += 8;
            return v;
        }

        double f64() {
            return Double.longBitsToDouble(i64());
        }

        String utf8() {
            int len = i32();
            if (len < 0) return null;
            need(len);
            String s;
            try {
                s = new String(data, pos, len, "UTF-8");
            } catch (java.io.UnsupportedEncodingException e) {
                s = new String(data, pos, len);
            }
            pos += len;
            return s;
        }

        byte[] blob() {
            int len = i32();
            if (len < 0) return null;
            need(len);
            byte[] out = new byte[len];
            System.arraycopy(data, pos, out, 0, len);
            pos += len;
            return out;
        }

        Object value() {
            int type = u8();
            switch (type) {
                case VAL_NULL:
                    return null;
                case VAL_INTEGER:
                    return Long.valueOf(i64());
                case VAL_FLOAT:
                    return Double.valueOf(f64());
                case VAL_STRING:
                    return utf8();
                case VAL_BLOB:
                    return blob();
                default:
                    throw new SQLiteException("bad SQLite value tag " + type);
            }
        }

        Object[] values() {
            int count = i32();
            if (count < 0) return null;
            Object[] out = new Object[count];
            for (int i = 0; i < count; i++) out[i] = value();
            return out;
        }
    }

    /** Reads response status; throws the mapped guest exception on error. */
    static Reader check(byte[] response) {
        if (response == null) {
            throw new SQLiteException("SQLite host bridge unavailable");
        }
        Reader reader = new Reader(response);
        int status = reader.i32();
        if (status != 0) {
            String cls = reader.utf8();
            String msg = reader.utf8();
            throw mapException(cls, msg);
        }
        return reader;
    }

    private static RuntimeException mapException(String cls, String msg) {
        if (msg == null) msg = "";
        if (cls != null) {
            if (cls.contains("SQLiteConstraintException")) {
                return new SQLiteConstraintException(msg);
            }
            if (cls.contains("SQLiteDatabaseLockedException")) {
                return new SQLiteDatabaseLockedException(msg);
            }
            if (cls.contains("SQLiteFullException")) {
                return new SQLiteFullException(msg);
            }
            if (cls.contains("IllegalArgumentException")) {
                return new IllegalArgumentException(msg);
            }
            if (cls.contains("IllegalStateException")) {
                return new IllegalStateException(msg);
            }
            if (cls.contains("UnsupportedOperationException")) {
                return new UnsupportedOperationException(msg);
            }
        }
        return new SQLiteException(msg);
    }
}