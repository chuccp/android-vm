package android.renderscript;

/**
 * AOSP 同形的 4x4 浮点矩阵容器（RenderScript 兼容类型）。
 *
 * <p>索引约定与 AOSP android.renderscript.Matrix4f 一致：{@code get(row, col)}
 * 对应底层数组 {@code row * 4 + col}，{@code loadMultiply} 按该索引做矩阵乘法。
 */
public class Matrix4f {
    private final float[] mMat;

    public Matrix4f() {
        mMat = new float[16];
        loadIdentity();
    }

    public Matrix4f(float[] dataArray) {
        mMat = new float[16];
        if (dataArray != null) {
            int n = Math.min(dataArray.length, 16);
            System.arraycopy(dataArray, 0, mMat, 0, n);
        }
    }

    public float[] getArray() {
        return mMat;
    }

    public float get(int x, int y) {
        return mMat[(x * 4) + y];
    }

    public void set(int x, int y, float v) {
        mMat[(x * 4) + y] = v;
    }

    public void loadIdentity() {
        for (int i = 0; i < 16; i++) {
            mMat[i] = 0f;
        }
        mMat[0] = 1f;
        mMat[5] = 1f;
        mMat[10] = 1f;
        mMat[15] = 1f;
    }

    public void load(Matrix4f src) {
        if (src == null) return;
        System.arraycopy(src.mMat, 0, mMat, 0, 16);
    }

    public void loadTranspose(Matrix4f src) {
        if (src == null) return;
        float[] tmp = new float[16];
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) {
                tmp[(i * 4) + j] = src.mMat[(j * 4) + i];
            }
        }
        System.arraycopy(tmp, 0, mMat, 0, 16);
    }

    public void transpose() {
        loadTranspose(this);
    }

    public void multiply(Matrix4f rhs) {
        loadMultiply(this, rhs);
    }

    public void loadMultiply(Matrix4f lhs, Matrix4f rhs) {
        if (lhs == null || rhs == null) return;
        float[] result = new float[16];
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) {
                float sum = 0f;
                for (int k = 0; k < 4; k++) {
                    sum += lhs.get(i, k) * rhs.get(k, j);
                }
                result[(i * 4) + j] = sum;
            }
        }
        System.arraycopy(result, 0, mMat, 0, 16);
    }

    public void translate(float x, float y, float z) {
        Matrix4f t = new Matrix4f();
        t.set(0, 3, x);
        t.set(1, 3, y);
        t.set(2, 3, z);
        multiply(t);
    }

    public void rotate(float rad, float x, float y, float z) {
        float len = (float) Math.sqrt(x * x + y * y + z * z);
        if (len == 0f) return;
        x /= len;
        y /= len;
        z /= len;
        float c = (float) Math.cos(rad);
        float s = (float) Math.sin(rad);
        float t = 1f - c;
        Matrix4f r = new Matrix4f();
        r.set(0, 0, t * x * x + c);
        r.set(0, 1, t * x * y - s * z);
        r.set(0, 2, t * x * z + s * y);
        r.set(1, 0, t * x * y + s * z);
        r.set(1, 1, t * y * y + c);
        r.set(1, 2, t * y * z - s * x);
        r.set(2, 0, t * x * z - s * y);
        r.set(2, 1, t * y * z + s * x);
        r.set(2, 2, t * z * z + c);
        multiply(r);
    }

    public void scale(float x, float y, float z) {
        Matrix4f s = new Matrix4f();
        s.set(0, 0, x);
        s.set(1, 1, y);
        s.set(2, 2, z);
        multiply(s);
    }

    public void inverse() {
        // 通用 4x4 高斯-约旦消元求逆（AOSP Matrix4f.inverse 语义）。
        float[] inv = new float[16];
        float[] a = new float[16];
        System.arraycopy(mMat, 0, a, 0, 16);
        for (int i = 0; i < 4; i++) inv[i * 4 + i] = 1f;
        for (int col = 0; col < 4; col++) {
            int pivot = col;
            float max = Math.abs(a[col * 4 + col]);
            for (int row = col + 1; row < 4; row++) {
                float v = Math.abs(a[row * 4 + col]);
                if (v > max) {
                    max = v;
                    pivot = row;
                }
            }
            if (max < 1e-12f) {
                loadIdentity();
                return;
            }
            if (pivot != col) {
                for (int j = 0; j < 4; j++) {
                    float tmp = a[col * 4 + j];
                    a[col * 4 + j] = a[pivot * 4 + j];
                    a[pivot * 4 + j] = tmp;
                    tmp = inv[col * 4 + j];
                    inv[col * 4 + j] = inv[pivot * 4 + j];
                    inv[pivot * 4 + j] = tmp;
                }
            }
            float diag = a[col * 4 + col];
            for (int j = 0; j < 4; j++) {
                a[col * 4 + j] /= diag;
                inv[col * 4 + j] /= diag;
            }
            for (int row = 0; row < 4; row++) {
                if (row == col) continue;
                float factor = a[row * 4 + col];
                for (int j = 0; j < 4; j++) {
                    a[row * 4 + j] -= factor * a[col * 4 + j];
                    inv[row * 4 + j] -= factor * inv[col * 4 + j];
                }
            }
        }
        System.arraycopy(inv, 0, mMat, 0, 16);
    }
}
