package android.text.style;

import android.text.Layout;

/** AOSP android.text.style.AlignmentSpan：段落对齐方式 span。 */
public interface AlignmentSpan extends ParagraphStyle {
    Layout.Alignment getAlignment();

    /** AOSP AlignmentSpan.Standard：固定对齐方式的段落 span。 */
    class Standard implements AlignmentSpan {
        private final Layout.Alignment mAlignment;

        public Standard(Layout.Alignment align) {
            mAlignment = align;
        }

        @Override
        public Layout.Alignment getAlignment() {
            return mAlignment;
        }
    }
}
