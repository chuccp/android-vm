package android.text;

import java.lang.reflect.Array;
import java.util.ArrayList;

/**
 * Minimal AOSP android.text.SpannableString.
 *
 * <p>Keeps the immutable character sequence plus a mutable span table. The
 * span table uses the same {@code mSpans}/{@code mSpanRange} layout consumed by
 * the host text snapshot bridge, so spans added by templates (color, style,
 * relative size, typeface, strikethrough) reach the renderer.
 */
public class SpannableString implements Spannable, CharSequence {

    private final String mText;
    private final ArrayList<Object> mSpans = new ArrayList<>();
    private final ArrayList<int[]> mSpanRange = new ArrayList<>();

    public SpannableString(CharSequence source) {
        mText = source == null ? "" : source.toString();
    }

    public SpannableString(CharSequence source, int start, int end) {
        mText = source == null ? "" : source.subSequence(start, end).toString();
    }

    @Override
    public int length() {
        return mText.length();
    }

    @Override
    public char charAt(int index) {
        return mText.charAt(index);
    }

    @Override
    public CharSequence subSequence(int start, int end) {
        return mText.subSequence(start, end);
    }

    public static SpannableString valueOf(CharSequence source) {
        if (source instanceof SpannableString) return (SpannableString) source;
        return new SpannableString(source);
    }

    @Override
    public String toString() {
        return mText;
    }

    public void getChars(int start, int end, char[] dest, int destoff) {
        mText.getChars(start, end, dest, destoff);
    }

    @Override
    public void setSpan(Object what, int start, int end, int flags) {
        if (what == null) return;
        int s = Math.max(0, Math.min(start, mText.length()));
        int e = Math.max(s, Math.min(end, mText.length()));
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == what) {
                mSpanRange.get(i)[0] = s;
                mSpanRange.get(i)[1] = e;
                return;
            }
        }
        mSpans.add(what);
        mSpanRange.add(new int[]{s, e});
    }

    @Override
    public void removeSpan(Object what) {
        if (what == null) return;
        for (int i = mSpans.size() - 1; i >= 0; i--) {
            if (mSpans.get(i) == what) {
                mSpans.remove(i);
                mSpanRange.remove(i);
            }
        }
    }

    @Override
    public int getSpanStart(Object tag) {
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == tag) return mSpanRange.get(i)[0];
        }
        return -1;
    }

    @Override
    public int getSpanEnd(Object tag) {
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == tag) return mSpanRange.get(i)[1];
        }
        return -1;
    }

    @Override
    public int getSpanFlags(Object tag) {
        for (int i = 0; i < mSpans.size(); i++) {
            if (mSpans.get(i) == tag) return Spanned.SPAN_EXCLUSIVE_EXCLUSIVE;
        }
        return 0;
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> T[] getSpans(int start, int end, Class<T> type) {
        java.util.ArrayList<T> hits = new java.util.ArrayList<>();
        for (int i = 0; i < mSpans.size(); i++) {
            Object span = mSpans.get(i);
            int[] range = mSpanRange.get(i);
            if (range[1] <= start) continue;
            if (range[0] >= end && !(range[0] == start && range[1] == end)) continue;
            if (type == null || type.isInstance(span)) hits.add((T) span);
        }
        T[] result = (T[]) Array.newInstance(type == null ? Object.class : type, hits.size());
        for (int i = 0; i < hits.size(); i++) result[i] = hits.get(i);
        return result;
    }

    @Override
    public int nextSpanTransition(int start, int limit, Class type) {
        int next = limit;
        for (int i = 0; i < mSpans.size(); i++) {
            Object span = mSpans.get(i);
            if (type != null && !type.isInstance(span)) continue;
            int[] range = mSpanRange.get(i);
            if (range[0] > start && range[0] < next) next = range[0];
            if (range[1] > start && range[1] < next) next = range[1];
        }
        return next;
    }

    
    @Override
    public boolean equals(Object o) {
        if (o == this) return true;
        if (o instanceof Spanned && o instanceof CharSequence) {
            CharSequence other = (CharSequence) o;
            return mText.equals(other.toString());
        }
        return false;
    }

    @Override
    public int hashCode() {
        return mText.hashCode();
    }
}