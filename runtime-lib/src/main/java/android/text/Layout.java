package android.text;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;

/**
 * 文本布局基类（AOSP android.text.Layout 公开面）。
 *
 * <p>行折断与度量走 Paint.measureText / getFontMetricsInt（宿主字体栈），
 * 与真实 TextView 的排版、命中映射（LinkMovementMethod 坐标→偏移）保持同口径；
 * 字体栈不可用时 Paint 自身会回落网格近似。
 */
public class Layout {

    /** 对齐方式（AOSP Layout.Alignment 枚举）。 */
    public enum Alignment {
        ALIGN_NORMAL,
        ALIGN_OPPOSITE,
        ALIGN_CENTER,
        ALIGN_LEFT,
        ALIGN_RIGHT
    }

    static final int DIR_LEFT_TO_RIGHT = 1;
    static final int DIR_RIGHT_TO_LEFT = -1;

    final CharSequence mText;
    final TextPaint mPaint;
    final int mWidth;
    final Alignment mAlignment;
    final float mSpacingMult;
    final float mSpacingAdd;
    final boolean mIncludePad;
    final TextUtils$TruncateAt mEllipsize;
    final int mEllipsizedWidth;

    // 行折断结果（构造时算好）
    final int mLineCount;
    final int[] mLineStarts;   // 行起点（含），长度 = lineCount
    final int[] mLineEnds;     // 行终点（不含换行符）
    final int mLinePitch;      // 相邻行顶间距（px）
    final int mTopPad;         // includeFontPadding 首行上方额外留白
    final int mBottomPad;      // 末行下方额外留白
    final int mBaselineOffset;

    protected Layout(CharSequence source, TextPaint paint, int width, Alignment align,
                     float spacingMult, float spacingAdd, boolean includePad,
                     TextUtils$TruncateAt ellipsize, int ellipsizedWidth) {
        if (width < 0) {
            throw new IllegalArgumentException("Layout: negative width " + width);
        }
        this.mText = source != null ? source : "";
        this.mPaint = paint != null ? paint : new TextPaint();
        this.mWidth = width;
        this.mAlignment = align != null ? align : Alignment.ALIGN_NORMAL;
        this.mSpacingMult = spacingMult <= 0f ? 1f : spacingMult;
        this.mSpacingAdd = spacingAdd;
        this.mIncludePad = includePad;
        this.mEllipsize = ellipsize;
        this.mEllipsizedWidth = ellipsizedWidth;

        final Paint.FontMetricsInt fm = this.mPaint.getFontMetricsInt();
        final float base = (fm.descent - fm.ascent) * this.mSpacingMult + this.mSpacingAdd;
        this.mLinePitch = Math.max(1, (int) Math.ceil(base));
        this.mTopPad = includePad ? Math.max(0, fm.ascent - fm.top) : 0;
        this.mBottomPad = includePad ? Math.max(0, fm.bottom - fm.descent) : 0;
        this.mBaselineOffset = (includePad ? -fm.top : -fm.ascent);

        int[][] lines = breakLines(this.mText, this.mPaint,
                this.mEllipsizedWidth > 0 ? this.mEllipsizedWidth : this.mWidth);
        this.mLineStarts = lines[0];
        this.mLineEnds = lines[1];
        this.mLineCount = this.mLineStarts.length;
    }

    /** 真实 Paint 度量折行（贪心：优先空格断行，长词按字符断）。 */
    static int[][] breakLines(CharSequence text, Paint paint, int width) {
        int len = text.length();
        int[] starts = new int[Math.max(4, len / 16 + 2)];
        int[] ends = new int[starts.length];
        int n = 0;
        int pos = 0;
        if (len == 0) {
            return new int[][] {{0}, {0}};
        }
        while (pos <= len) {
            int nl = pos;
            while (nl < len && text.charAt(nl) != '\n') nl++;
            int paraEnd = nl;
            if (paraEnd == pos) {
                if (n == starts.length) {
                    starts = grow(starts);
                    ends = grow(ends);
                }
                starts[n] = pos;
                ends[n] = pos;
                n++;
            } else {
                int s = pos;
                while (s < paraEnd) {
                    float whole = paint.measureText(text, s, paraEnd);
                    int e;
                    if (width <= 0) {
                        e = paraEnd;
                    } else if (whole <= width) {
                        e = paraEnd;
                    } else {
                        e = fitEnd(paint, text, s, paraEnd, width);
                        if (e <= s) e = s + 1;
                        if (e < paraEnd) {
                            // 行尾断在最后一个空格后（尾随空白留在本行）。
                            int sp = -1;
                            for (int j = e - 1; j > s; j--) {
                                if (text.charAt(j) == ' ') {
                                    sp = j;
                                    break;
                                }
                            }
                            if (sp > s) e = sp + 1;
                        }
                        if (e > paraEnd) e = paraEnd;
                    }
                    if (n == starts.length) {
                        starts = grow(starts);
                        ends = grow(ends);
                    }
                    starts[n] = s;
                    ends[n] = e;
                    n++;
                    s = e;
                }
            }
            if (nl >= len) break;
            pos = nl + 1;
            if (pos == len) {
                if (n == starts.length) {
                    starts = grow(starts);
                    ends = grow(ends);
                }
                starts[n] = pos;
                ends[n] = pos;
                n++;
                break;
            }
        }
        int[] outS = new int[n];
        int[] outE = new int[n];
        System.arraycopy(starts, 0, outS, 0, n);
        System.arraycopy(ends, 0, outE, 0, n);
        return new int[][] {outS, outE};
    }

    private static int fitEnd(Paint paint, CharSequence text, int start, int end, int width) {
        int lo = start + 1;
        int hi = end;
        int best = start + 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            float w = paint.measureText(text, start, mid);
            if (w <= width) {
                best = mid;
                lo = mid + 1;
            } else {
                hi = mid - 1;
            }
        }
        return Math.min(best, end);
    }

    private static int[] grow(int[] a) {
        int[] b = new int[a.length * 2];
        System.arraycopy(a, 0, b, 0, a.length);
        return b;
    }

    // ---- 公开面（AOSP 形态）----

    public CharSequence getText() {
        return this.mText;
    }

    public TextPaint getPaint() {
        return this.mPaint;
    }

    public int getWidth() {
        return this.mWidth;
    }

    public int getEllipsizedWidth() {
        return this.mEllipsizedWidth;
    }

    public void increaseWidthTo(int wid) {
        // 宽度由构造型固定；此处保留空实现兼容旧调用。
    }

    public int getHeight() {
        return getLineBottom(this.mLineCount - 1);
    }

    public int getLineCount() {
        return this.mLineCount;
    }

    public int getLineTop(int line) {
        if (line <= 0) return 0;
        if (line >= this.mLineCount) return this.mLineCount * this.mLinePitch;
        return line * this.mLinePitch;
    }

    public int getLineBottom(int line) {
        if (line < 0) return 0;
        if (line >= this.mLineCount - 1) {
            return this.mLineCount * this.mLinePitch + this.mBottomPad;
        }
        return (line + 1) * this.mLinePitch;
    }

    public int getLineDescent(int line) {
        return this.mPaint.getFontMetricsInt().descent;
    }

    public int getLineAscent(int line) {
        return this.mPaint.getFontMetricsInt().ascent;
    }

    public int getLineBaseline(int line) {
        return getLineTop(line) + this.mBaselineOffset;
    }

    public int getLineBounds(int line, Rect bounds) {
        int top = getLineTop(line);
        int bottom = getLineBottom(line);
        if (bounds != null) {
            bounds.set(0, top, getLineMax(line) > 0 ? (int) getLineMax(line) : 0, bottom);
        }
        return getLineBaseline(line);
    }

    public int getLineStart(int line) {
        if (line < 0) return 0;
        if (line >= this.mLineCount) return this.mText.length();
        return this.mLineStarts[line];
    }

    public int getLineEnd(int line) {
        if (line < 0) return 0;
        if (line >= this.mLineCount) return this.mText.length();
        return this.mLineEnds[line];
    }

    public int getLineVisibleEnd(int line) {
        return getLineEnd(line);
    }

    public float getLineWidth(int line) {
        int s = getLineStart(line);
        int e = getLineEnd(line);
        if (e <= s) return 0f;
        int ve = e;
        while (ve > s && this.mText.charAt(ve - 1) == ' ') ve--;
        return this.mPaint.measureText(this.mText, s, ve);
    }

    public float getLineMax(int line) {
        return getLineWidth(line);
    }

    public float getLineLeft(int line) {
        if (getParagraphDirection(line) == DIR_RIGHT_TO_LEFT) {
            return this.mWidth - getLineWidth(line);
        }
        if (this.mAlignment == Alignment.ALIGN_CENTER) {
            return Math.max(0f, (this.mWidth - getLineWidth(line)) * 0.5f);
        }
        if (this.mAlignment == Alignment.ALIGN_OPPOSITE || this.mAlignment == Alignment.ALIGN_RIGHT) {
            return Math.max(0f, this.mWidth - getLineWidth(line));
        }
        return 0f;
    }

    public float getLineRight(int line) {
        return getLineLeft(line) + getLineWidth(line);
    }

    public int getParagraphDirection(int line) {
        return DIR_LEFT_TO_RIGHT;
    }

    public boolean isRtlCharAt(int off) {
        return false;
    }

    public int getLineForOffset(int offset) {
        int low = 0;
        int high = this.mLineCount - 1;
        while (low <= high) {
            int mid = (low + high) >> 1;
            int start = this.mLineStarts[mid];
            int end = this.mLineEnds[mid];
            if (offset < start) {
                high = mid - 1;
            } else if (offset > end || (offset == end && mid < this.mLineCount - 1
                    && offset >= this.mLineStarts[mid + 1])) {
                low = mid + 1;
            } else {
                return mid;
            }
        }
        return this.mLineCount - 1 < 0 ? 0 : this.mLineCount - 1;
    }

    public int getLineForVertical(int vertical) {
        if (vertical <= 0) return 0;
        int line = this.mLinePitch > 0 ? vertical / this.mLinePitch : 0;
        if (line < 0) line = 0;
        if (line >= this.mLineCount) line = this.mLineCount - 1;
        return line;
    }

    public float getHorizontal(int offset) {
        return getPrimaryHorizontal(offset);
    }

    public float getPrimaryHorizontal(int offset) {
        int line = getLineForOffset(offset);
        int start = getLineStart(line);
        int end = getLineEnd(line);
        int off = offset;
        if (off < start) off = start;
        if (off > end) off = end;
        float x = off > start ? this.mPaint.measureText(this.mText, start, off) : 0f;
        return getLineLeft(line) + x;
    }

    public float getSecondaryHorizontal(int offset) {
        return getPrimaryHorizontal(offset);
    }

    public float getParagraphLeft(int line) {
        return getLineLeft(line);
    }

    public float getParagraphRight(int line) {
        return getLineRight(line);
    }

    public int getOffsetForHorizontal(int line, float horiz) {
        if (line < 0) line = 0;
        if (line >= this.mLineCount) line = this.mLineCount - 1;
        int start = getLineStart(line);
        int end = getLineEnd(line);
        if (end <= start) return start;
        float x = horiz - getLineLeft(line);
        if (x <= 0f) return start;
        int lo = 0;
        int hi = end - start;
        int best = 0;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            float w = mid == 0 ? 0f : this.mPaint.measureText(this.mText, start, start + mid);
            if (w <= x) {
                best = mid;
                lo = mid + 1;
            } else {
                hi = mid - 1;
            }
        }
        return start + best;
    }

    public int getOffsetToLeftOf(int offset) {
        return offset > 0 ? offset - 1 : 0;
    }

    public int getOffsetToRightOf(int offset) {
        return offset + 1;
    }

    public int getEllipsisCount(int line) {
        return 0;
    }

    public int getTopPadding() {
        return this.mTopPad;
    }

    public int getBottomPadding() {
        return this.mBottomPad;
    }

    public float getSpacingAdd() {
        return this.mSpacingAdd;
    }

    public float getSpacingMultiplier() {
        return this.mSpacingMult;
    }

    public Alignment getAlignment() {
        return this.mAlignment;
    }

    public Alignment getParagraphAlignment(int line) {
        return this.mAlignment;
    }

    public void getSelectionPath(int start, int end, Path dest) {
        if (dest == null) return;
        dest.reset();
        if (end <= start) return;
        int len = this.mText.length();
        if (start < 0) start = 0;
        if (end > len) end = len;
        if (end <= start) return;
        int firstLine = getLineForOffset(start);
        int lastLine = getLineForOffset(end - 1);
        for (int line = firstLine; line <= lastLine; line++) {
            int ls = getLineStart(line);
            int le = getLineEnd(line);
            int s = Math.max(start, ls);
            int e = Math.min(end, le);
            float x1 = getPrimaryHorizontal(s);
            float x2 = getPrimaryHorizontal(e);
            float top = getLineTop(line);
            float bottom = getLineBottom(line);
            dest.addRect(Math.min(x1, x2), top, Math.max(x1, x2), bottom, Path.Direction.CW);
        }
    }

    public int getEllipsisStart(int line) {
        return -1;
    }

    // ---- 绘制面 ----

    public void draw(Canvas canvas) {
        draw(canvas, null, null, 0);
    }

    public void draw(Canvas canvas, Path highlight, Paint highlightPaint, int cursorOffset) {
        if (canvas == null) return;
        for (int line = 0; line < this.mLineCount; line++) {
            int start = getLineStart(line);
            int end = getLineEnd(line);
            if (end > start) {
                String text = this.mText.subSequence(start, end).toString();
                canvas.drawText(text, getLineLeft(line), getLineBaseline(line), this.mPaint);
            }
        }
    }

    // ---- 静态测量面 ----

    public static float getDesiredWidth(CharSequence source, TextPaint paint) {
        return getDesiredWidth(source, 0, source == null ? 0 : source.length(), paint);
    }

    public static float getDesiredWidth(CharSequence source, int start, int end,
                                        TextPaint paint) {
        if (source == null) return 0f;
        TextPaint p = paint != null ? paint : new TextPaint();
        if (end > source.length()) end = source.length();
        if (start < 0) start = 0;
        float max = 0f;
        int para = start;
        for (int i = start; i <= end; i++) {
            if (i == end || source.charAt(i) == '\n') {
                if (i > para) {
                    float w = p.measureText(source, para, i);
                    if (w > max) max = w;
                }
                para = i + 1;
            }
        }
        return max;
    }

    public int getParagraphDirectionAt(int line) {
        return getParagraphDirection(line);
    }

    public static class Directions {
    }
}
