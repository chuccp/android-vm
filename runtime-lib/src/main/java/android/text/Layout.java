package android.text;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.text.style.CharacterStyle;
import android.text.style.LineHeightSpan;
import android.text.style.MetricAffectingSpan;
import android.text.style.ReplacementSpan;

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
    final int mLinePitch;      // 基础字号行距（px，兼容旧字段）
    final int mTopPad;         // includeFontPadding 首行上方额外留白
    final int mBottomPad;      // 末行下方额外留白
    final int mBaselineOffset;

    // 逐行度量：span（字号/字体/ReplacementSpan/LineHeightSpan）会改变行高与基线，
    // 因此每行单独记录 top/bottom/baseline/ascent/descent（AOSP 行度量语义）。
    final int[] mLineTops;
    final int[] mLineBottoms;
    final int[] mLineBaselines;
    final int[] mLineAscents;
    final int[] mLineDescents;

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

        int[][] lines = this.breakLines(this.mText, this.mPaint,
                this.mEllipsizedWidth > 0 ? this.mEllipsizedWidth : this.mWidth);
        this.mLineStarts = lines[0];
        this.mLineEnds = lines[1];
        this.mLineCount = this.mLineStarts.length;
        this.mLineTops = new int[this.mLineCount];
        this.mLineBottoms = new int[this.mLineCount];
        this.mLineBaselines = new int[this.mLineCount];
        this.mLineAscents = new int[this.mLineCount];
        this.mLineDescents = new int[this.mLineCount];
        this.computeLineMetrics();
    }

    /** 真实 Paint 度量折行（贪心：优先空格断行，长词按字符断；span 感知）。 */
    int[][] breakLines(CharSequence text, Paint paint, int width) {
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
                    float whole = measureStyled(text, paint, s, paraEnd);
                    int e;
                    if (width <= 0) {
                        e = paraEnd;
                    } else if (whole <= width) {
                        e = paraEnd;
                    } else {
                        e = fitEndStyled(text, paint, s, paraEnd, width);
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

    private int fitEndStyled(CharSequence text, Paint paint, int start, int end, int width) {
        int lo = start + 1;
        int hi = end;
        int best = start + 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            float w = measureStyled(text, paint, start, mid);
            if (w <= width) {
                best = mid;
                lo = mid + 1;
            } else {
                hi = mid - 1;
            }
        }
        return Math.min(best, end);
    }

    /** 在 pos 处取生效中的 CharacterStyle span 并应用到临时 Paint 副本。 */
    private TextPaint styledPaintAt(CharSequence text, Paint base, int pos, boolean forDraw) {
        TextPaint tp = new TextPaint(base);
        Spanned sp = text instanceof Spanned ? (Spanned) text : null;
        if (sp == null || text.length() == 0) return tp;
        int p = pos < 0 ? 0 : (pos >= text.length() ? text.length() - 1 : pos);
        Object[] spans = sp.getSpans(p, p + 1, CharacterStyle.class);
        if (spans == null || spans.length == 0) return tp;
        if (forDraw) {
            for (Object s : spans) {
                if (s instanceof MetricAffectingSpan) {
                    try {
                        ((MetricAffectingSpan) s).updateMeasureState(tp);
                    } catch (RuntimeException ignored) {
                    }
                }
            }
            for (Object s : spans) {
                if (s instanceof CharacterStyle) {
                    try {
                        ((CharacterStyle) s).updateDrawState(tp);
                    } catch (RuntimeException ignored) {
                    }
                }
            }
        } else {
            for (Object s : spans) {
                try {
                    if (s instanceof MetricAffectingSpan) {
                        ((MetricAffectingSpan) s).updateMeasureState(tp);
                    } else if (s instanceof CharacterStyle) {
                        ((CharacterStyle) s).updateDrawState(tp);
                    }
                } catch (RuntimeException ignored) {
                }
            }
        }
        return tp;
    }

    private ReplacementSpan findReplacementSpanAt(Spanned sp, int pos, int limit) {
        if (sp == null || pos >= limit || pos < 0 || pos >= mText.length()) return null;
        Object[] spans = sp.getSpans(pos, Math.min(pos + 1, mText.length()),
                ReplacementSpan.class);
        if (spans == null) return null;
        for (Object o : spans) {
            ReplacementSpan rs = (ReplacementSpan) o;
            int s = sp.getSpanStart(rs);
            int e = sp.getSpanEnd(rs);
            if (s <= pos && pos < e) return rs;
        }
        return null;
    }

    /** 从 pos 开始到下一个样式边界（任一 CharacterStyle span 的起止点）的终点。 */
    private int nextStyleBoundary(Spanned sp, int pos, int limit) {
        int next = limit;
        if (sp != null) {
            Object[] spans = sp.getSpans(pos, limit, CharacterStyle.class);
            if (spans != null) {
                for (Object o : spans) {
                    int s = sp.getSpanStart(o);
                    int e = sp.getSpanEnd(o);
                    if (s > pos && s < next) next = s;
                    if (e > pos && e < next) next = e;
                }
            }
        }
        return Math.max(pos + 1, Math.min(next, limit));
    }

    /** span 感知宽度度量：按样式分段求和，ReplacementSpan 用 getSize 宽度。 */
    private float measureStyled(CharSequence text, Paint base, int start, int end) {
        if (end <= start) return 0f;
        if (!(text instanceof Spanned)) {
            return base.measureText(text, start, end);
        }
        Spanned sp = (Spanned) text;
        float total = 0f;
        int pos = start;
        while (pos < end) {
            ReplacementSpan repl = findReplacementSpanAt(sp, pos, end);
            if (repl != null) {
                int rs = sp.getSpanStart(repl);
                int re = sp.getSpanEnd(repl);
                int rEnd = Math.max(pos + 1, Math.min(end, re));
                TextPaint tp = styledPaintAt(text, base, pos, false);
                try {
                    total += repl.getSize(tp, text, rs, re, new Paint.FontMetricsInt());
                } catch (RuntimeException ignored) {
                }
                pos = rEnd;
                continue;
            }
            int runEnd = nextStyleBoundary(sp, pos, end);
            TextPaint tp = styledPaintAt(text, base, pos, false);
            total += tp.measureText(text, pos, runEnd);
            pos = runEnd;
        }
        return total;
    }

    /** 逐行计算 span 感知度量，并应用 LineHeightSpan。 */
    private void computeLineMetrics() {
        final Paint.FontMetricsInt baseFm = this.mPaint.getFontMetricsInt();
        final Spanned spanned = mText instanceof Spanned ? (Spanned) mText : null;
        int cursor = 0;
        for (int line = 0; line < mLineCount; line++) {
            int ls = mLineStarts[line];
            int le = mLineEnds[line];
            int ascent = baseFm.ascent;
            int descent = baseFm.descent;
            int top = baseFm.top;
            int bottom = baseFm.bottom;
            if (spanned != null && le > ls) {
                int pos = ls;
                while (pos < le) {
                    ReplacementSpan repl = findReplacementSpanAt(spanned, pos, le);
                    if (repl != null) {
                        int rs = spanned.getSpanStart(repl);
                        int re = spanned.getSpanEnd(repl);
                        int rEnd = Math.max(pos + 1, Math.min(le, re));
                        TextPaint tp = styledPaintAt(spanned, mPaint, pos, false);
                        Paint.FontMetricsInt rfm = new Paint.FontMetricsInt();
                        try {
                            repl.getSize(tp, mText, rs, re, rfm);
                        } catch (RuntimeException ignored) {
                        }
                        if (rfm.ascent != 0 || rfm.descent != 0) {
                            ascent = Math.min(ascent, rfm.ascent);
                            descent = Math.max(descent, rfm.descent);
                            top = Math.min(top, rfm.top);
                            bottom = Math.max(bottom, rfm.bottom);
                        }
                        pos = rEnd;
                        continue;
                    }
                    int runEnd = nextStyleBoundary(spanned, pos, le);
                    TextPaint tp = styledPaintAt(spanned, mPaint, pos, false);
                    Paint.FontMetricsInt fm = tp.getFontMetricsInt();
                    ascent = Math.min(ascent, fm.ascent);
                    descent = Math.max(descent, fm.descent);
                    top = Math.min(top, fm.top);
                    bottom = Math.max(bottom, fm.bottom);
                    pos = runEnd;
                }
            }
            Paint.FontMetricsInt fm = new Paint.FontMetricsInt();
            fm.ascent = ascent;
            fm.descent = descent;
            fm.top = top;
            fm.bottom = bottom;
            boolean modified = false;
            if (spanned != null && mText.length() > 0) {
                int qs = Math.min(ls, mText.length());
                int qe = Math.min(Math.max(le, ls + 1), mText.length());
                if (qe > qs) {
                    Object[] lhs = spanned.getSpans(qs, qe, LineHeightSpan.class);
                    if (lhs != null && lhs.length > 0) {
                        TextPaint basePaint = styledPaintAt(spanned, mPaint, qs, false);
                        int lineHeight = mIncludePad ? (fm.bottom - fm.top)
                                : (fm.descent - fm.ascent);
                        for (Object o : lhs) {
                            try {
                                if (o instanceof LineHeightSpan.WithDensity) {
                                    ((LineHeightSpan.WithDensity) o).chooseHeight(
                                            mText, ls, le, cursor, lineHeight, fm, basePaint);
                                } else if (o instanceof LineHeightSpan) {
                                    ((LineHeightSpan) o).chooseHeight(
                                            mText, ls, le, cursor, lineHeight, fm);
                                }
                                modified = true;
                                lineHeight = fm.descent - fm.ascent;
                            } catch (RuntimeException ignored) {
                            }
                        }
                    }
                }
            }
            if (modified) {
                ascent = fm.ascent;
                descent = fm.descent;
                top = fm.top;
                bottom = fm.bottom;
            }
            int baselineOffset = mIncludePad ? -top : -ascent;
            int contentHeight = mIncludePad ? (bottom - top) : (descent - ascent);
            if (contentHeight < 1) contentHeight = 1;
            float scaled = contentHeight * mSpacingMult + mSpacingAdd;
            int height = Math.max(1, (int) Math.ceil(scaled));
            mLineTops[line] = cursor;
            mLineBottoms[line] = cursor + height;
            mLineAscents[line] = ascent;
            mLineDescents[line] = descent;
            int baseline = cursor + baselineOffset;
            if (baseline < cursor) baseline = cursor;
            if (baseline > cursor + height) baseline = cursor + height;
            mLineBaselines[line] = baseline;
            cursor += height;
        }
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
        return this.mLineCount > 0 ? getLineBottom(this.mLineCount - 1) : 0;
    }

    public int getLineCount() {
        return this.mLineCount;
    }

    public int getLineTop(int line) {
        if (this.mLineCount <= 0) return 0;
        if (line <= 0) return 0;
        if (line >= this.mLineCount) return this.mLineBottoms[this.mLineCount - 1];
        return this.mLineTops[line];
    }

    public int getLineBottom(int line) {
        if (this.mLineCount <= 0 || line < 0) return 0;
        if (line >= this.mLineCount) return this.mLineBottoms[this.mLineCount - 1];
        return this.mLineBottoms[line];
    }

    public int getLineDescent(int line) {
        if (this.mLineCount <= 0) return this.mPaint.getFontMetricsInt().descent;
        if (line < 0) line = 0;
        if (line >= this.mLineCount) line = this.mLineCount - 1;
        return this.mLineDescents[line];
    }

    public int getLineAscent(int line) {
        if (this.mLineCount <= 0) return this.mPaint.getFontMetricsInt().ascent;
        if (line < 0) line = 0;
        if (line >= this.mLineCount) line = this.mLineCount - 1;
        return this.mLineAscents[line];
    }

    public int getLineBaseline(int line) {
        if (this.mLineCount <= 0) return 0;
        if (line < 0) line = 0;
        if (line >= this.mLineCount) line = this.mLineCount - 1;
        return this.mLineBaselines[line];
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
        return measureStyled(this.mText, this.mPaint, s, ve);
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
        if (this.mLineCount <= 0) return 0;
        if (vertical <= 0) return 0;
        int lo = 0;
        int hi = this.mLineCount - 1;
        int best = this.mLineCount - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            if (vertical < this.mLineBottoms[mid]) {
                best = mid;
                hi = mid - 1;
            } else {
                lo = mid + 1;
            }
        }
        return best;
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
        float x = off > start ? measureStyled(this.mText, this.mPaint, start, off) : 0f;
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
            float w = mid == 0 ? 0f : measureStyled(this.mText, this.mPaint, start, start + mid);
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
        final Spanned spanned = mText instanceof Spanned ? (Spanned) mText : null;
        for (int line = 0; line < this.mLineCount; line++) {
            int start = getLineStart(line);
            int end = getLineEnd(line);
            if (end <= start) continue;
            float x = getLineLeft(line);
            int baseline = getLineBaseline(line);
            int top = getLineTop(line);
            int bottom = getLineBottom(line);
            if (spanned == null) {
                String text = mText.subSequence(start, end).toString();
                canvas.drawText(text, x, baseline, mPaint);
                continue;
            }
            int pos = start;
            while (pos < end) {
                ReplacementSpan repl = findReplacementSpanAt(spanned, pos, end);
                TextPaint tp = styledPaintAt(mText, mPaint, pos, true);
                if (repl != null) {
                    int rs = spanned.getSpanStart(repl);
                    int re = spanned.getSpanEnd(repl);
                    int rEnd = Math.max(pos + 1, Math.min(end, re));
                    int width;
                    try {
                        width = repl.getSize(tp, mText, rs, re, null);
                    } catch (RuntimeException e) {
                        width = Math.round(tp.measureText(mText, pos, rEnd));
                    }
                    try {
                        repl.draw(canvas, mText, rs, re, x, top, baseline, bottom, tp);
                    } catch (RuntimeException ignored) {
                    }
                    x += width;
                    pos = rEnd;
                    continue;
                }
                int runEnd = nextStyleBoundary(spanned, pos, end);
                String chunk = mText.subSequence(pos, runEnd).toString();
                canvas.drawText(chunk, x, baseline, tp);
                x += tp.measureText(mText, pos, runEnd);
                pos = runEnd;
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
