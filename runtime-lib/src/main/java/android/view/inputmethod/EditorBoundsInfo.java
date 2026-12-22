package android.view.inputmethod;

import android.graphics.RectF;

/** Guest 侧 android.view.inputmethod.EditorBoundsInfo（API 33+ 公开面补齐）。 */
public final class EditorBoundsInfo {
    private final RectF mEditorBounds;
    private final RectF mHandwritingBounds;

    private EditorBoundsInfo(Builder b) {
        mEditorBounds = b.mEditorBounds;
        mHandwritingBounds = b.mHandwritingBounds;
    }

    public RectF getEditorBounds() { return mEditorBounds; }
    public RectF getHandwritingBounds() { return mHandwritingBounds; }

    public static final class Builder {
        private RectF mEditorBounds;
        private RectF mHandwritingBounds;

        public Builder() {
        }

        public Builder setEditorBounds(RectF bounds) {
            mEditorBounds = bounds;
            return this;
        }

        public Builder setHandwritingBounds(RectF bounds) {
            mHandwritingBounds = bounds;
            return this;
        }

        public EditorBoundsInfo build() {
            return new EditorBoundsInfo(this);
        }
    }
}
