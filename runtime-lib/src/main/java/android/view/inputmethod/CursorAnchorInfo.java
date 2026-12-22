package android.view.inputmethod;

import android.graphics.Matrix;

/** Guest 侧 android.view.inputmethod.CursorAnchorInfo（AOSP 公开面补齐）。 */
public final class CursorAnchorInfo {
    public static final int FLAG_HAS_VISIBLE_REGION = 0x01;
    public static final int FLAG_HAS_INVISIBLE_REGION = 0x02;
    public static final int FLAG_IS_RTL = 0x04;

    private final int mSelectionStart;
    private final int mSelectionEnd;
    private final int mComposingTextStart;
    private final CharSequence mComposingText;
    private final float mInsertionMarkerHorizontal;
    private final float mInsertionMarkerTop;
    private final float mInsertionMarkerBottom;
    private final int mInsertionMarkerFlags;
    private final Matrix mMatrix;
    private final EditorBoundsInfo mEditorBoundsInfo;

    private CursorAnchorInfo(Builder b) {
        mSelectionStart = b.mSelectionStart;
        mSelectionEnd = b.mSelectionEnd;
        mComposingTextStart = b.mComposingTextStart;
        mComposingText = b.mComposingText;
        mInsertionMarkerHorizontal = b.mInsertionMarkerHorizontal;
        mInsertionMarkerTop = b.mInsertionMarkerTop;
        mInsertionMarkerBottom = b.mInsertionMarkerBottom;
        mInsertionMarkerFlags = b.mInsertionMarkerFlags;
        mMatrix = b.mMatrix;
        mEditorBoundsInfo = b.mEditorBoundsInfo;
    }

    public int getSelectionStart() { return mSelectionStart; }
    public int getSelectionEnd() { return mSelectionEnd; }
    public int getComposingTextStart() { return mComposingTextStart; }
    public CharSequence getComposingText() { return mComposingText; }
    public float getInsertionMarkerHorizontal() { return mInsertionMarkerHorizontal; }
    public float getInsertionMarkerTop() { return mInsertionMarkerTop; }
    public float getInsertionMarkerBottom() { return mInsertionMarkerBottom; }
    public int getInsertionMarkerFlags() { return mInsertionMarkerFlags; }
    public Matrix getMatrix() { return mMatrix; }
    public EditorBoundsInfo getEditorBoundsInfo() { return mEditorBoundsInfo; }

    public static final class Builder {
        private int mSelectionStart = -1;
        private int mSelectionEnd = -1;
        private int mComposingTextStart = -1;
        private CharSequence mComposingText;
        private float mInsertionMarkerHorizontal;
        private float mInsertionMarkerTop;
        private float mInsertionMarkerBottom;
        private int mInsertionMarkerFlags;
        private Matrix mMatrix;
        private EditorBoundsInfo mEditorBoundsInfo;

        public Builder() {
        }

        public Builder(CursorAnchorInfo info) {
            if (info != null) {
                mSelectionStart = info.mSelectionStart;
                mSelectionEnd = info.mSelectionEnd;
                mComposingTextStart = info.mComposingTextStart;
                mComposingText = info.mComposingText;
                mInsertionMarkerHorizontal = info.mInsertionMarkerHorizontal;
                mInsertionMarkerTop = info.mInsertionMarkerTop;
                mInsertionMarkerBottom = info.mInsertionMarkerBottom;
                mInsertionMarkerFlags = info.mInsertionMarkerFlags;
                mMatrix = info.mMatrix;
                mEditorBoundsInfo = info.mEditorBoundsInfo;
            }
        }

        public void reset() {
            mSelectionStart = -1;
            mSelectionEnd = -1;
            mComposingTextStart = -1;
            mComposingText = null;
            mInsertionMarkerHorizontal = 0f;
            mInsertionMarkerTop = 0f;
            mInsertionMarkerBottom = 0f;
            mInsertionMarkerFlags = 0;
            mMatrix = null;
            mEditorBoundsInfo = null;
        }

        public Builder setSelectionRange(int start, int end) {
            mSelectionStart = start;
            mSelectionEnd = end;
            return this;
        }

        public Builder setComposingText(int composingTextStart, CharSequence composingText) {
            mComposingTextStart = composingTextStart;
            mComposingText = composingText;
            return this;
        }

        public Builder setInsertionMarkerLocation(float horizontal, float baseline,
                float bottom, float top, int flags) {
            mInsertionMarkerHorizontal = horizontal;
            mInsertionMarkerTop = top;
            mInsertionMarkerBottom = bottom;
            mInsertionMarkerFlags = flags;
            return this;
        }

        public Builder addCharacterBounds(int index, float left, float top, float right,
                float bottom, int flags) {
            return this;
        }

        public Builder setMatrix(Matrix matrix) {
            mMatrix = matrix;
            return this;
        }

        public Builder setEditorBoundsInfo(EditorBoundsInfo boundsInfo) {
            mEditorBoundsInfo = boundsInfo;
            return this;
        }

        public Builder addVisibleLineBounds(float left, float top, float right, float bottom) {
            return this;
        }

        public CursorAnchorInfo build() {
            return new CursorAnchorInfo(this);
        }
    }
}
