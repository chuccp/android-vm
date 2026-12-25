package android.text;

/** Android framework InputFilter public API (interface + standard nested filters). */
public interface InputFilter {

    CharSequence filter(CharSequence source, int start, int end,
                        Spanned dest, int dstart, int dend);

    /** AOSP InputFilter.LengthFilter: limits the buffer length to mMax. */
    class LengthFilter implements InputFilter {
        private final int mMax;

        public LengthFilter(int max) {
            mMax = max;
        }

        public int getMax() {
            return mMax;
        }

        @Override
        public CharSequence filter(CharSequence source, int start, int end,
                                   Spanned dest, int dstart, int dend) {
            int keep = mMax - (dest.length() - (dend - dstart));
            if (keep <= 0) {
                return "";
            } else if (keep >= end - start) {
                return null;
            } else {
                keep += start;
                if (keep > start && keep - 1 < source.length()
                        && Character.isHighSurrogate(source.charAt(keep - 1))) {
                    --keep;
                    if (keep == start) {
                        return "";
                    }
                }
                return source.subSequence(start, keep);
            }
        }

        @Override
        public String toString() {
            return "LengthFilter(" + mMax + ")";
        }
    }

    /** AOSP InputFilter.AllCaps: upper-cases inserted text. */
    class AllCaps implements InputFilter {
        public AllCaps() {}

        @Override
        public CharSequence filter(CharSequence source, int start, int end,
                                   Spanned dest, int dstart, int dend) {
            if (source == null || start >= end) return null;
            StringBuilder out = null;
            for (int i = start; i < end; i++) {
                char c = source.charAt(i);
                char u = Character.toUpperCase(c);
                if (out != null) out.append(u);
                else if (u != c) {
                    out = new StringBuilder(end - start);
                    out.append(source, start, i).append(u);
                }
            }
            if (out == null) return null;
            return out.toString();
        }
    }
}
