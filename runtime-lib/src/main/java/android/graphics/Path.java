package android.graphics;

import java.util.ArrayList;

/**
 * 路径（AOSP android.graphics.Path 公开面；§31.7 C 档 lib——复杂类禁 native）。
 * 几何状态 = 命令序列（moveTo/lineTo/quadTo/cubicTo/close）；transform 作用于
 * 命令坐标；布尔运算 op 后置（骨架返回 false/占位）。光栅化语义经 Canvas
 * drawPath 缝（后置）。
 */
public class Path {
    public enum Direction {
        CW,
        CCW
    }

    public enum FillType {
        WINDING,
        EVEN_ODD,
        INVERSE_WINDING,
        INVERSE_EVEN_ODD
    }

    public enum Op {
        DIFFERENCE,
        INTERSECT,
        UNION,
        XOR,
        REVERSE_DIFFERENCE,
        REPLACE
    }

    // 命令编码：0=MOVE, 1=LINE, 2=QUAD, 3=CUBIC, 4=CLOSE（float 参数紧随）
    private final ArrayList<float[]> mOps = new ArrayList<float[]>();
    private FillType mFillType = FillType.WINDING;
    private float mLastX;
    private float mLastY;
    private float mStartX;
    private float mStartY;

    public Path() {
    }

    public Path(Path src) {
        set(src);
    }

    public void set(Path src) {
        this.mOps.clear();
        if (src != null) {
            for (int i = 0; i < src.mOps.size(); i++) {
                float[] op = src.mOps.get(i);
                this.mOps.add(op.clone());
            }
            this.mFillType = src.mFillType;
            this.mLastX = src.mLastX;
            this.mLastY = src.mLastY;
            this.mStartX = src.mStartX;
            this.mStartY = src.mStartY;
        }
    }

    public void reset() {
        this.mOps.clear();
        this.mFillType = FillType.WINDING;
        this.mLastX = 0;
        this.mLastY = 0;
        this.mStartX = 0;
        this.mStartY = 0;
    }

    public void rewind() {
        this.mOps.clear();
        this.mLastX = 0;
        this.mLastY = 0;
        this.mStartX = 0;
        this.mStartY = 0;
    }

    public boolean isEmpty() {
        return this.mOps.isEmpty();
    }

    public void setFillType(FillType ft) {
        this.mFillType = ft != null ? ft : FillType.WINDING;
    }

    public FillType getFillType() {
        return this.mFillType;
    }

    /** Exact operation snapshot used by framework parcel bridges. */
    public float[] copyOperations() {
        int count = 0;
        for (int i = 0; i < mOps.size(); i++) count += mOps.get(i).length;
        float[] out = new float[count];
        int offset = 0;
        for (int i = 0; i < mOps.size(); i++) {
            float[] op = mOps.get(i);
            for (int j = 0; j < op.length; j++) out[offset++] = op[j];
        }
        return out;
    }

    /** Restores an exact operation snapshot produced by {@link #copyOperations()}. */
    public void setOperations(float[] operations) {
        reset();
        if (operations == null) return;
        int index = 0;
        while (index < operations.length) {
            int command = (int) operations[index++];
            int count;
            switch (command) {
                case 0: count = 2; break;
                case 1: count = 2; break;
                case 2: count = 4; break;
                case 3: count = 6; break;
                case 4: count = 0; break;
                default: return;
            }
            if (index + count > operations.length) return;
            float[] op = new float[count + 1];
            op[0] = command;
            for (int i = 0; i < count; i++) op[i + 1] = operations[index++];
            mOps.add(op);
            if (command == 0) {
                mStartX = mLastX = op[1];
                mStartY = mLastY = op[2];
            } else if (command == 1) {
                mLastX = op[1];
                mLastY = op[2];
            } else if (command == 2) {
                mLastX = op[3];
                mLastY = op[4];
            } else if (command == 3) {
                mLastX = op[5];
                mLastY = op[6];
            } else if (command == 4) {
                mLastX = mStartX;
                mLastY = mStartY;
            }
        }
    }

    public int getFillTypeOrdinal() {
        return mFillType.ordinal();
    }

    public void moveTo(float x, float y) {
        this.mOps.add(new float[] {0, x, y});
        this.mLastX = x;
        this.mLastY = y;
        this.mStartX = x;
        this.mStartY = y;
    }

    public void rMoveTo(float dx, float dy) {
        moveTo(this.mLastX + dx, this.mLastY + dy);
    }

    public void lineTo(float x, float y) {
        this.mOps.add(new float[] {1, x, y});
        this.mLastX = x;
        this.mLastY = y;
    }

    public void rLineTo(float dx, float dy) {
        lineTo(this.mLastX + dx, this.mLastY + dy);
    }

    public void quadTo(float x1, float y1, float x2, float y2) {
        this.mOps.add(new float[] {2, x1, y1, x2, y2});
        this.mLastX = x2;
        this.mLastY = y2;
    }

    public void rQuadTo(float dx1, float dy1, float dx2, float dy2) {
        quadTo(this.mLastX + dx1, this.mLastY + dy1, this.mLastX + dx2, this.mLastY + dy2);
    }

    public void cubicTo(float x1, float y1, float x2, float y2, float x3, float y3) {
        this.mOps.add(new float[] {3, x1, y1, x2, y2, x3, y3});
        this.mLastX = x3;
        this.mLastY = y3;
    }

    public void rCubicTo(float dx1, float dy1, float dx2, float dy2, float dx3, float dy3) {
        cubicTo(this.mLastX + dx1, this.mLastY + dy1,
                this.mLastX + dx2, this.mLastY + dy2,
                this.mLastX + dx3, this.mLastY + dy3);
    }

    public void arcTo(RectF oval, float startAngle, float sweepAngle) {
        arcTo(oval, startAngle, sweepAngle, false);
    }

    public void addArc(RectF oval, float startAngle, float sweepAngle) {
        arcTo(oval, startAngle, sweepAngle, true);
    }

    public void addArc(float left, float top, float right, float bottom,
                       float startAngle, float sweepAngle) {
        addArc(new RectF(left, top, right, bottom), startAngle, sweepAngle);
    }

    // AOSP Path.arcTo 的 float 矩形重载（AndroidX FragmentManager 的圆角裁剪
    // 等路径会直接调用；缺它会在打开内容页 onCreate 抛 NoSuchMethodError）。
    public void arcTo(float left, float top, float right, float bottom,
                      float startAngle, float sweepAngle, boolean forceMoveTo) {
        arcTo(new RectF(left, top, right, bottom), startAngle, sweepAngle, forceMoveTo);
    }

    public void arcTo(RectF oval, float startAngle, float sweepAngle, boolean forceMoveTo) {
        if (oval == null || sweepAngle == 0f) return;
        float cx = oval.centerX();
        float cy = oval.centerY();
        float rx = oval.width() * 0.5f;
        float ry = oval.height() * 0.5f;
        float a0 = (float) Math.toRadians(startAngle);
        float startX = cx + rx * (float) Math.cos(a0);
        float startY = cy + ry * (float) Math.sin(a0);
        if (forceMoveTo) moveTo(startX, startY);
        else lineTo(startX, startY);
        int steps = Math.max(1, (int) Math.ceil(Math.abs(sweepAngle) / 90f));
        float delta = (float) Math.toRadians(sweepAngle / steps);
        float alpha = 4f / 3f * (float) Math.tan(delta / 4f);
        float angle = a0;
        for (int i = 0; i < steps; i++) {
            float next = angle + delta;
            float cos0 = (float) Math.cos(angle);
            float sin0 = (float) Math.sin(angle);
            float cos1 = (float) Math.cos(next);
            float sin1 = (float) Math.sin(next);
            float x1 = cx + rx * cos0 - rx * alpha * sin0;
            float y1 = cy + ry * sin0 + ry * alpha * cos0;
            float x2 = cx + rx * cos1 + rx * alpha * sin1;
            float y2 = cy + ry * sin1 - ry * alpha * cos1;
            float x3 = cx + rx * cos1;
            float y3 = cy + ry * sin1;
            cubicTo(x1, y1, x2, y2, x3, y3);
            angle = next;
        }
    }

    public void close() {
        this.mOps.add(new float[] {4});
        this.mLastX = this.mStartX;
        this.mLastY = this.mStartY;
    }

    public void addRect(RectF rect, Direction dir) {
        if (rect == null) return;
        addRect(rect.left, rect.top, rect.right, rect.bottom, dir);
    }

    public void addRect(float left, float top, float right, float bottom, Direction dir) {
        moveTo(left, top);
        if (dir == Direction.CCW) {
            lineTo(left, bottom);
            lineTo(right, bottom);
            lineTo(right, top);
        } else {
            lineTo(right, top);
            lineTo(right, bottom);
            lineTo(left, bottom);
        }
        close();
    }

    public void addRect(Rect rect, Direction dir) {
        if (rect != null) addRect(rect.left, rect.top, rect.right, rect.bottom, dir);
    }

    public void addCircle(float x, float y, float radius, Direction dir) {
        RectF oval = new RectF(x - radius, y - radius, x + radius, y + radius);
        addOval(oval, dir);
    }

    public void addOval(RectF oval, Direction dir) {
        addOval(oval, 0, 360, dir);
    }

    public void addOval(RectF oval, float startAngle, float sweepAngle, Direction dir) {
        if (oval == null) return;
        if (dir == Direction.CCW && sweepAngle > 0f) sweepAngle = -sweepAngle;
        arcTo(oval, startAngle, sweepAngle, true);
        close();
    }

    public void addRoundRect(RectF rect, float rx, float ry, Direction dir) {
        if (rect == null) return;
        float w = rect.width();
        float h = rect.height();
        rx = Math.max(0f, Math.min(rx, w * 0.5f));
        ry = Math.max(0f, Math.min(ry, h * 0.5f));
        if (rx == 0f || ry == 0f) {
            addRect(rect, dir);
            return;
        }
        float[] radii = new float[] {rx, ry, rx, ry, rx, ry, rx, ry};
        addRoundRect(rect, radii, dir);
    }

    public void addRoundRect(RectF rect, float[] radii, Direction dir) {
        if (rect == null) return;
        if (radii == null || radii.length < 8) {
            addRect(rect, dir);
            return;
        }
        float w = rect.width();
        float h = rect.height();
        float[] r = radii.clone();
        for (int i = 0; i < 8; i += 2) {
            r[i] = Math.max(0f, Math.min(r[i], w * 0.5f));
            r[i + 1] = Math.max(0f, Math.min(r[i + 1], h * 0.5f));
        }
        boolean ccw = dir == Direction.CCW;
        if (!ccw) {
            moveTo(rect.left + r[0], rect.top);
            lineTo(rect.right - r[2], rect.top);
            if (r[2] > 0f && r[3] > 0f) {
                arcTo(new RectF(rect.right - 2 * r[2], rect.top,
                        rect.right, rect.top + 2 * r[3]), -90, 90, false);
            }
            lineTo(rect.right, rect.bottom - r[5]);
            if (r[4] > 0f && r[5] > 0f) {
                arcTo(new RectF(rect.right - 2 * r[4], rect.bottom - 2 * r[5],
                        rect.right, rect.bottom), 0, 90, false);
            }
            lineTo(rect.left + r[6], rect.bottom);
            if (r[6] > 0f && r[7] > 0f) {
                arcTo(new RectF(rect.left, rect.bottom - 2 * r[7],
                        rect.left + 2 * r[6], rect.bottom), 90, 90, false);
            }
            lineTo(rect.left, rect.top + r[1]);
            if (r[0] > 0f && r[1] > 0f) {
                arcTo(new RectF(rect.left, rect.top,
                        rect.left + 2 * r[0], rect.top + 2 * r[1]), 180, 90, false);
            }
        } else {
            moveTo(rect.left + r[0], rect.top);
            if (r[0] > 0f && r[1] > 0f) {
                arcTo(new RectF(rect.left, rect.top,
                        rect.left + 2 * r[0], rect.top + 2 * r[1]), -90, -90, false);
            }
            lineTo(rect.left, rect.bottom - r[7]);
            if (r[6] > 0f && r[7] > 0f) {
                arcTo(new RectF(rect.left, rect.bottom - 2 * r[7],
                        rect.left + 2 * r[6], rect.bottom), 180, -90, false);
            }
            lineTo(rect.right - r[4], rect.bottom);
            if (r[4] > 0f && r[5] > 0f) {
                arcTo(new RectF(rect.right - 2 * r[4], rect.bottom - 2 * r[5],
                        rect.right, rect.bottom), 90, -90, false);
            }
            lineTo(rect.right, rect.top + r[3]);
            if (r[2] > 0f && r[3] > 0f) {
                arcTo(new RectF(rect.right - 2 * r[2], rect.top,
                        rect.right, rect.top + 2 * r[3]), 0, -90, false);
            }
        }
        close();
    }

    public void addRoundRect(float left, float top, float right, float bottom, float rx, float ry,
                             Direction dir) {
        addRoundRect(new RectF(left, top, right, bottom), rx, ry, dir);
    }

    public void addRoundRect(float left, float top, float right, float bottom,
                             float[] radii, Direction dir) {
        addRoundRect(new RectF(left, top, right, bottom), radii, dir);
    }

    public void addPath(Path src) {
        addPath(src, 0, 0);
    }

    public void addPath(Path src, float dx, float dy) {
        if (src == null) return;
        for (int i = 0; i < src.mOps.size(); i++) {
            float[] op = src.mOps.get(i).clone();
            for (int j = 1; j < op.length; j += 2) {
                op[j] += dx;
                op[j + 1] += dy;
            }
            this.mOps.add(op);
        }
    }

    public void addPath(Path src, Matrix matrix) {
        if (src == null) return;
        for (int i = 0; i < src.mOps.size(); i++) {
            float[] op = src.mOps.get(i).clone();
            if (matrix != null) {
                float[] pts = new float[op.length - 1];
                System.arraycopy(op, 1, pts, 0, pts.length);
                matrix.mapPoints(pts);
                System.arraycopy(pts, 0, op, 1, pts.length);
            }
            this.mOps.add(op);
        }
    }

    public void addPath(Path src, Matrix matrix, Path dst) {
        if (dst == null) return;
        dst.reset();
        dst.addPath(src, matrix);
    }

    public void offset(float dx, float dy) {
        offset(dx, dy, null);
    }

    public void offset(float dx, float dy, Path dst) {
        Path target = dst != null ? dst : this;
        if (dst != null) target.set(this);
        for (int i = 0; i < target.mOps.size(); i++) {
            float[] op = target.mOps.get(i);
            for (int j = 1; j < op.length; j += 2) {
                op[j] += dx;
                op[j + 1] += dy;
            }
        }
        target.mLastX += dx;
        target.mLastY += dy;
        target.mStartX += dx;
        target.mStartY += dy;
    }

    public void transform(Matrix matrix) {
        transform(matrix, null);
    }

    public void transform(Matrix matrix, Path dst) {
        if (matrix == null) return;
        Path target = dst != null ? dst : this;
        if (dst != null) target.set(this);
        for (int i = 0; i < target.mOps.size(); i++) {
            float[] op = target.mOps.get(i);
            if (op.length >= 3) {
                float[] pts = new float[op.length - 1];
                System.arraycopy(op, 1, pts, 0, pts.length);
                matrix.mapPoints(pts);
                System.arraycopy(pts, 0, op, 1, pts.length);
            }
        }
    }

    public boolean op(Path path1, Path path2, Op op) {
        if (path1 == null || path2 == null) return false;
        Path result = PathBoolean.combine(path1, path2, op);
        set(result);
        return true;
    }

    public boolean op(Path path, Op op) {
        return op(this, path, op);
    }

    public static boolean op(Path path1, Path path2, Path result, Op op) {
        if (path1 == null || path2 == null || result == null) return false;
        result.set(PathBoolean.combine(path1, path2, op));
        return true;
    }

    public void setLastPoint(float dx, float dy) {
        this.mLastX = dx;
        this.mLastY = dy;
    }

    float lastX() {
        return mLastX;
    }

    float lastY() {
        return mLastY;
    }

    public void incReserve(int extraPtCount) {
    }

    public void toggleInverseFillType() {
        switch (this.mFillType) {
            case WINDING:
                this.mFillType = FillType.INVERSE_WINDING;
                break;
            case EVEN_ODD:
                this.mFillType = FillType.INVERSE_EVEN_ODD;
                break;
            case INVERSE_WINDING:
                this.mFillType = FillType.WINDING;
                break;
            case INVERSE_EVEN_ODD:
                this.mFillType = FillType.EVEN_ODD;
                break;
        }
    }

    public void computeBounds(RectF bounds, boolean exact) {
        if (bounds == null) return;
        float minX = Float.MAX_VALUE;
        float minY = Float.MAX_VALUE;
        float maxX = -Float.MAX_VALUE;
        float maxY = -Float.MAX_VALUE;
        boolean any = false;
        for (int i = 0; i < this.mOps.size(); i++) {
            float[] op = this.mOps.get(i);
            for (int j = 1; j < op.length; j += 2) {
                any = true;
                if (op[j] < minX) minX = op[j];
                if (op[j] > maxX) maxX = op[j];
                if (op[j + 1] < minY) minY = op[j + 1];
                if (op[j + 1] > maxY) maxY = op[j + 1];
            }
        }
        if (any) {
            bounds.set(minX, minY, maxX, maxY);
        } else {
            bounds.setEmpty();
        }
    }

    /** 命令序列（包内渲染缝消费；勿外传）。 */
    ArrayList<float[]> ops() {
        return this.mOps;
    }

    /**
     * Flat float encoding for the Canvas bridge:
     * [contourCount, pointCount, closed, x,y,..., pointCount, closed, x,y...].
     */
    public float[] getRenderPathData() {
        ArrayList<PathGeometry.Contour> contours =
                PathGeometry.flatten(this, 0.25f);
        int size = 1;
        for (int i = 0; i < contours.size(); i++) {
            size += 2 + contours.get(i).points.size();
        }
        float[] data = new float[size];
        int index = 0;
        data[index++] = contours.size();
        for (int i = 0; i < contours.size(); i++) {
            PathGeometry.Contour contour = contours.get(i);
            data[index++] = contour.points.size() / 2;
            data[index++] = contour.closed ? 1 : 0;
            for (int j = 0; j < contour.points.size(); j++) {
                data[index++] = contour.points.get(j);
            }
        }
        return data;
    }

    /** Exact command stream used by the host Skia boolean bridge. */
    public float[] getCommandData() {
        int count = 0;
        for (int i = 0; i < mOps.size(); i++) count += mOps.get(i).length;
        float[] data = new float[count];
        int cursor = 0;
        for (int i = 0; i < mOps.size(); i++) {
            float[] op = mOps.get(i);
            System.arraycopy(op, 0, data, cursor, op.length);
            cursor += op.length;
        }
        return data;
    }

    /** Replaces this path from an exact command stream. */
    public void setCommandData(float[] data) {
        mOps.clear();
        mLastX = mLastY = mStartX = mStartY = 0f;
        if (data == null) return;
        int cursor = 0;
        while (cursor < data.length) {
            int verb = (int) data[cursor++];
            if (verb == 0 && cursor + 1 < data.length) {
                float x = data[cursor++];
                float y = data[cursor++];
                mOps.add(new float[] {0f, x, y});
                mLastX = mStartX = x;
                mLastY = mStartY = y;
            } else if (verb == 1 && cursor + 1 < data.length) {
                float x = data[cursor++];
                float y = data[cursor++];
                mOps.add(new float[] {1f, x, y});
                mLastX = x;
                mLastY = y;
            } else if (verb == 2 && cursor + 3 < data.length) {
                float[] op = {2f, data[cursor++], data[cursor++], data[cursor++],
                        data[cursor++]};
                mOps.add(op);
                mLastX = op[3];
                mLastY = op[4];
            } else if (verb == 3 && cursor + 5 < data.length) {
                float[] op = {3f, data[cursor++], data[cursor++], data[cursor++],
                        data[cursor++], data[cursor++], data[cursor++]};
                mOps.add(op);
                mLastX = op[5];
                mLastY = op[6];
            } else if (verb == 4) {
                mOps.add(new float[] {4f});
                mLastX = mStartX;
                mLastY = mStartY;
            } else {
                break;
            }
        }
    }
}
